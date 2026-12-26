#include "game/rifle.h"
#include "dev_switch.h"
#include "game/ai_fire.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/objects.h"
#include "game/movement_cursor.h"
#include "game/weapon.h"
#include "network/session.h"
#include "network/team_order.h"
#include "platform/rifle_input.h"
#include "mmi/controller.h"
#include "script/script_manager.h"
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace fsw::game::rifle {
bool locked() {
    using namespace script;
    auto* sm=CScriptManager::Get();
    return sm->locksOn && (sm->IsLocked(kActButton11) || sm->IsLocked(kActTargetPress) ||
                           sm->IsLocked(kActTargetFire) || sm->IsLocked(kActR1));
}
namespace {
using namespace input::rifle;
struct Holder {
    uint32_t actor=0, mode=0;
    bool operator==(const Holder&) const = default;
};
Holder sent, player[2];
uint32_t pending=0;

bool equipped(const CAISoldier& actor) {
    if (!actor.human || actor.IsDeadOrKnockedOut() || actor.human->HasStationaryWeapon()) return false;
    const auto* weapon=actor.human->weapons[0];
    return weapon && weapon->owner==actor.human && !weapon->stationary && (weapon->ammoKind==0 || weapon->ammoKind==5) && weapon->clipSize>0;
}
bool loads(const CAISoldier& s) { return s.human->IsQueuedTrigger(9) || s.human->IsQueuedTrigger(10) || s.human->IsQueuedTrigger(11); }
bool ready(const CAISoldier& s, bool loading=false) {
    return equipped(s) && s.team && s.ShouldEngage() && (s.team->flags200&0x200) && s.threatTracker.FireStatus()!=3 &&
           (loading || !loads(s)) && !s.IsCarrying() && !s.human->IsMoving() && !s.IsProne() && !locked() &&
           !CCinematicManager::Get()->Cineractive();
}

// The soldier with the rifle that his player holds. It is up as long as that says so every few seconds, so that a pull is a shot at once, and one round: without
// the waits that keep a squad's men from firing all at the same time. The rest is the squad's: he has to have the target before his sights, nobody of his own
// and no wall between, and what a round does is the rules' to say.
class InHands final : public CAISoldierPointFireAction {
    int slot=0;
    float remaining=0, waits=0;  // for a shot that can't be fired at once
    float harmless=0;            // so long the rounds that he fires hurt nobody (kHurtsEvery)
    bool shoots=false, runs=false, went=false;  // (runs: a machine gun whose trigger he holds; went: and rounds have gone)
    void stop() {
        if (std::exchange(runs,false) && soldier && soldier->human) soldier->human->CutBurst();
    }
public:
    bool begin(CAISoldier& s, int owner) {
        static constexpr float narrow=.9994f;
        PointFireArgs args;
        args.count=1;
        args.cone=&narrow;
        args.fireAtPoint=args.ammoCheck=args.bit15=true;
        slot=owner;
        if (!Setup(s,s.GetWorldPos()+s.GetStopFacing(),0,args)) return false;
        delay=0;
        return true;
    }
    void at(scene::Vec3 point, bool shot) {
        target=point, remaining=3;
        if (shot) shoots=true, waits=1;
        const auto* gun=soldier->human ? soldier->human->weapons[0] : nullptr;
        if (gun && gun->IsSAW()) {
            // (it goes on until he is told that the finger is off, or nothing more)
            if (shot) went&=runs, runs=true, waits=.7f;
            else if (runs && went) stop(), shoots=false;
            else runs=false;  // (a touch of the trigger is one round at least)
        }
    }
    bool Update(float dt) override {
        harmless=std::max(0.f,harmless-dt);
        if ((remaining-=dt)<=0 || !soldier || player[slot].actor!=soldier->name || !ready(*soldier,true)) { stop(); Finish(true); return false; }
        // (what the rest of his team is at goes on for him when the rifle is down, not while he changes the magazine)
        if (loads(*soldier)) { stop(); remaining=std::max(remaining,2.f); return CAISequenceAction::Update(dt); }
        if (!CAISequenceAction::Update(dt)) return false;
        if (!(flags&kLateSetupDone)) LateSetup();
        if (Finished()) return false;
        auto* human=soldier->human;
        auto* weapon=human ? human->weapons[0] : nullptr;
        if (!weapon || weapon->OutOfAmmo()) { stop(); Finish(true); return false; }
        soldier->ScannerAbort();
        soldier->scanFlags|=8u;
        const auto to=target-soldier->GetWorldPos();
        CAIScannerScan(*soldier,to,false,true,false,false);
        if (const int posture=ChooseFiringPosture(*soldier,(bits>>1)&1,false,false,0);!human->IsMoving() && human->GetIdlePosture()!=posture)
            soldier->SetStopPosture(posture,false,true);
        if (!shoots) return true;
        if ((waits-=dt)<=0) shoots=false, stop();
        // Of a burst the game lets the first round hurt. While the trigger is held a new one begins every few rounds, where the gun points by then.
        if (runs ? harmless>0 || !human->RoundIsReady() : !human->BurstIsOver()) return true;
        if (!human->IsSighted() || !human->world || weapon->muzzle<0) return true;
        const bool goes=runs;
        if (runs) human->CutBurst();
        if (soldier->FratricideRisk(false)) return true;
        soldier->SetFireSectorCone(cone,Normalize(to));
        const auto* threat=soldier->threatTracker.ChooseThreatInArc(cone,*soldier);
        auto aim=target;
        if (!soldier->HaveLOS(aim,human->world->World(weapon->muzzle).Translation(),false,true)) return true;
        weapon->envDamage=!threat;
        auto* hit=threat ? const_cast<CAISoldier*>(threat->target) : nullptr;
        const auto* vehicle=threat ? threat->vehicle : nullptr;
        if (hit) hit->TweakShootPos(aim,soldier);
        else if (vehicle) aim.y=vehicle->world->World(vehicle->node).Translation().y;
        // (a man of the squad spreads his rounds over three quarters of a degree to each side: these go where the sights are)
        const float spread=std::exchange(human->aimVariance,1.f);
        // (one that isn't to hurt is what the later rounds of a squad's burst are: seen, heard, and no dice are thrown for it)
        const bool hurts=harmless<=0;
        const bool fired=human->FireGun(0,aim,1,0,hit,!hurts || (threat && !threat->Visible()),vehicle);
        human->aimVariance=spread;
        if (fired) {
            if (hurts) harmless=goes ? kBurstHurtsEvery : kHurtsEvery;
            soldier->ammoCheckedFire=1;
            if (goes) went=true;
            else human->EndBurst(), shoots=false;
        }
        return true;
    }
};
// Nothing keeps him from it but an order to fire: that waits as long as the player does it with his own hands. (0x29f110: so does what a man is at when he
// is told to throw a grenade.)
bool idles(const CAISoldier& s) {
    for (const auto* a:s.actions) {
        if (a->flags&(CAIAction::kBackground|CAIAction::kFinished)) continue;
        const auto* point=dynamic_cast<const CAISoldierPointFireAction*>(a);
        if (!a->IsFire() || (a->flags&CAIAction::kAtomic) || (point && point->firing)) return false;
    }
    return true;
}
InHands* inHands(CAISoldier& s) {
    for (auto* a:s.actions) if (auto* mine=dynamic_cast<InHands*>(a);mine && !mine->Finished()) return mine;
    return nullptr;
}
}

void reset() { sent=player[0]=player[1]={}; pending=0; }
void sample(uint32_t word) {
    // A lockstep turn can span several polls. Keep the first edge until the tick.
    if (!word || !(pending&events) || ((pending&raise) && (word&events))) pending=word;
}
uint32_t take() { return std::exchange(pending,0); }

bool carried() {
    const auto& h=*CHUDCmd::Get();
    return h.viewed && equipped(*h.viewed) && !CCinematicManager::Get()->Cineractive();
}
bool enabled(bool points) {
    auto& h=*CHUDCmd::Get();
    return carried() && ready(*h.viewed,true) && h.GetCurrTeam()!=3 && h.CurrTeamCanOrder() &&
        (h.State()==&CHUDInactiveState::s_Instance || h.State()==&CHUDSoldierInactiveState::s_Instance ||
         (points && h.State()==&CHUDMoveCursorState::s_Instance)) &&
        (h.flags&1) && !locked() && (points || CMovementCursor::Get()->state==CMovementCursor::kStateOff);
}
void submit(uint32_t word) {
    if (!word && !sent.actor) return;
    Holder next;
    if (valid(word) && word) {
        auto* h=CHUDCmd::Get();
        auto* s=h->viewed;
        if (s && equipped(*s) && s->team && h->GetCurrTeam()!=3 && (h->flags&1) && !locked() &&
            coop::CanCommand(UIGetTeamID(s->team))) {
            next={s->name,word&(held|manual)};
            if ((word&events) && !enabled()) word=next.mode;
        }
    }
    if (!next.actor) word=0;
    if (next==sent && !(word&events)) return;
    sent=next;
    auto order=coop::EncodeRifle(next.actor,word);
    if (coop::QueuedOrders()) coop::Queue(std::move(order));
    else coop::Dispatch(order);
}

bool manualReload(const CWeapon& weapon) {
    if (!weapon.owner || !weapon.owner->aiSoldier) return false;
    auto* s=weapon.owner->aiSoldier;
    if (!s->human || s->human->weapons[0]!=&weapon) return false;
    for (int i=0;i<2;++i)
        if ((player[i].mode&manual) && player[i].actor==s->name &&
            (!coop::ContinuingSolo() || i==coop::Index())) return true;
    return false;
}

xr::Rounds rounds() {
    const auto* s=CHUDCmd::Get()->viewed;
    if (!s || !equipped(*s)) return {};
    const auto& w=*s->human->weapons[0];
    const bool changes=loads(*s);
    return {w.clip,w.clipSize,w.ReserveAmmo(),changes,w.IsSAW() ? xr::reload::SupportGun : w.typeCrc==0xc6cf8dc3u ? xr::reload::Marksman : xr::reload::Carbine,w.IsSAW()};
}
uint32_t aimed(uint32_t word, scene::Vec3 line) {
    const auto* s=CHUDCmd::Get()->viewed;
    if (!(word&(fire|raise)) || !s || !s->human || !shown.weapon) return word;
    const auto at=GenerateTargetPointFromRay(shown.eye,Normalize(line),nullptr,true,true,100.f)-SoldierEyePos(s);
    // (what is as near as that has two directions)
    if (Dot(at,at)<4*4) return word;
    const auto way=Normalize(at);
    return Dot(way,Normalize(line))>.98f ? (word&(held|manual|fire|raise))|aim(way) : word;
}

bool clear(uint32_t word) {
    const auto* s=CHUDCmd::Get()->viewed;
    return !(word&fire) || !s || !s->human || HaveSafeShotAt(*s,GenerateTargetPointFromRay(SoldierEyePos(s),Normalize(unpack(word)),nullptr,true,true,100.f));
}

// Executed under the sender's PlayerScope on both peers. An order can become
// ineligible in transit. A well-formed refusal still consumes its turn.
bool receive(CAISoldier* s, uint32_t word) {
    if (!valid(word) || bool(s)!=bool(word)) return false;
    if (s && (!s->team || !coop::CanCommand(UIGetTeamID(s->team)) || UIGetTeamID(s->team)==3)) return false;
    auto& holder=player[coop::Index()];
    holder={};
    if (!s || !equipped(*s) || locked()) return true;
    holder={s->name,word&(held|manual)};
    if (!(word&events)) return true;
    auto* w=s->human->weapons[0];
    auto* mine=inHands(*s);
    const bool allowed=ready(*s) && (mine || idles(*s));
    if (fsw::DevSwitch("FSW_DEV_XR_LOG"))
        std::fprintf(stderr,"XR rifle v %u %08x %08x ready %d busy %d ammo %d/%d\n",unsigned(MMI::BOLTVBlankCount),
                     s->name,word,int(allowed),int(s->IsBusy()),w->clip,w->ReserveAmmo());
    if (!allowed) return true;
    if (word&reload) {
        if (w->clip<w->clipSize && w->ReserveAmmo()>0 && w->ReloadForUse() && fsw::DevSwitch("FSW_DEV_XR_LOG"))
            std::fprintf(stderr,"XR reload %08x ammo %d/%d\n",s->name,w->clip,w->ReserveAmmo());
        return true;
    }
    if (w->OutOfAmmo() || (w->clip<=0 && w->ReserveAmmo()<=0)) return true;
    auto point=GenerateTargetPointFromRay(SoldierEyePos(s),Normalize(unpack(word)),nullptr,true,true,100.f);
    const bool safe=HaveSafeShotAt(*s,point);
    if (fsw::DevSwitch("FSW_DEV_XR_LOG"))
        std::fprintf(stderr,"XR point %.2f %.2f %.2f safe %d\n",
                     double(point.x),double(point.y),double(point.z),int(safe));
    if (!safe && (word&fire)) {
        if (mine) mine->at(point,false);
        return true;
    }
    if (mine) { mine->at(point,(word&fire)!=0); return true; }
    auto action=std::make_unique<InHands>();
    if (!action->begin(*s,coop::Index())) return true;
    action->at(point,(word&fire)!=0);
    auto* order=action.get();
    if (CAIManager::Get()->AddAction(std::move(action),true)) order->Queue();
    return true;
}
} // namespace fsw::game::rifle
