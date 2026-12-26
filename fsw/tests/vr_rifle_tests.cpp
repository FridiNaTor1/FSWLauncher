#include "platform/xr_actor.h"
#include "platform/xr_rifle.h"
#include "game/rifle.h"
#include "platform/point_input.h"
#include <fstream>
#include <vector>
#include "game/ai_fire.h"
#include "game/objects.h"
#include "game/weapon.h"
#include "game/players.h"
#include "network/team_order.h"
#include "managers/replay_manager.h"
#include "managers/random_manager.h"
#include "script/script_manager.h"
#include <cstdio>
#include <cstdlib>

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr,"%d: %s\n",__LINE__,#c); return 1; } } while (0)
#define CHECK_WORD(w) do { if (!input::rifle::valid(w)) std::fprintf(stderr,"%d: a word that isn't one\n",__LINE__), std::exit(1); } while (0)
int main() {
    using namespace fsw;
    using namespace input::rifle;
    // What the hands make of it is told by xr_rifle_tests; here the word that goes into the game
    xr::Sample s;
    s.focused=true;
    s.time=1;
    s.reference=s.head=scene::PoseMatrix({},{});
    xr::Rifle control;
    constexpr auto base=held|manual;
    // A tick, and the picture before it
    const auto tick=[&](bool embodied=true,bool fires=true) {
        s.time+=1/60.;
        control.picture(s);
        const auto word=control.update(s,embodied,true,fires);
        // (now and then it says where the rifle points)
        CHECK_WORD(word);
        return word&raise ? word&(held|manual) : word;
    };
    auto& h=s.hand[1];
    h.valid=h.squeeze=true;
    h.grip=h.aim=scene::PoseMatrix({},{.12f,-.24f,-.23f});
    CHECK(!tick(false) && !tick(false) && !control.raised);
    // A controller's trigger that was pulled before the rifle came up is no shot
    s.buttons=input::kCross;
    // (and as long as the rifle is down the soldier sees to the magazine himself)
    CHECK(tick()==held && tick()==base && control.raised && tick()==base);
    s.buttons=0;
    CHECK(tick()==base);
    s.buttons=input::kCross;
    const auto shot=tick();
    CHECK(valid(shot) && (shot&fire) && unpack(shot).z==-255 && (control.consumed&input::kCross));
    CHECK(tick()==base);
    s.buttons=input::kSquare;
    CHECK(tick()==(base|reload) && tick()==base);
    s.buttons=0;
    CHECK(tick()==base);
    // Where nobody may fire he is told so, once
    s.buttons=input::kCross;
    CHECK(tick(true,false)==base && control.refused && tick(true,false)==base && !control.refused && control.raised);
    s.buttons=0;
    s.focused=false;
    CHECK(!tick() && !control.raised);
    s.focused=true;
    h.squeeze=false;
    CHECK(tick()==base && !control.raised);
    // Bare hands: up, a finger that curls, the other hand down to the belt for a new magazine, and down
    {
        namespace pf=xr::performer;
        const pf::Man man;
        xr::Fingers fingers[2];
        xr::place.tall=man.tall;
        const auto hold=[&](float seconds,const auto& pose) {
            uint32_t all=0;
            int shots=0,loads=0;
            for (const double end=s.time+seconds;s.time<end;) {
                for (int i:{0,1}) if (!fingers[i].read(pf::joints(man,pose(i),i),s.hand[i])) s.hand[i]={};
                all=tick(), shots+=(all&fire)!=0, loads+=(all&reload)!=0;
            }
            return std::pair{shots,loads};
        };
        const auto up=[&](float pull) { return [&,pull](int i) { return pf::rifle(man,i,1,0,0,.3f,pull,.5f); }; };
        const auto down=[&](int) { return pf::ArmPose{}; };
        CHECK(hold(1,down)==std::pair(0,0) && !control.raised);
        CHECK(hold(1,up(0))==std::pair(0,0) && control.raised);
        CHECK(hold(.4f,up(1))==std::pair(1,0) && hold(.4f,up(0))==std::pair(0,0) && hold(.4f,up(1))==std::pair(1,0) && hold(.4f,up(0))==std::pair(0,0));
        CHECK(hold(.6f,[&](int i) { return i ? up(0)(i) : pf::ArmPose{-10,-58,.62f,{-.2f,-.3f,-1},{-1,0,0},.6f}; })==std::pair(0,1) && control.raised && control.magazine.at==xr::Magazine::At::Hand);
        CHECK(hold(.6f,up(0))==std::pair(0,0) && control.raised && control.magazine.seated==1);
        CHECK(hold(1,down)==std::pair(0,0) && !control.raised);
    }
    ini::Document doc;
    doc.set("vr","manual_reload","0");
    xr::preferences.load(doc);
    CHECK(tick()==held);
    xr::preferences.ownFire=false;
    xr::preferences.save(doc);
    xr::preferences.load(doc);
    CHECK(!tick());
    CHECK(!valid(base|fire) && !valid(shot|reload) && !valid(held|reload));
    game::rifle::sample(shot);
    game::rifle::sample(base);
    CHECK(game::rifle::take()==shot && !game::rifle::take());

    CReplayManager writer,reader;
    CRandomManager random;
    writer.StartRecording(random);
    uint32_t sequence[]={base,shot,base,base|reload,0};
    unsigned ms=0;
    for (auto word:sequence) {
        game::CInputMapManager::ReplayInput pad;
        pad.rifle=word;
        ms+=20;
        CHECK(writer.UpdateRecord(20,ms,random) && writer.RecordInput(pad,true,true));
    }
    writer.Freeze();
    CHECK(reader.StartPlayback(writer.Save(ms),random));
    ms=0;
    for (auto word:sequence) {
        CHECK(reader.ReadFrame(ms,random)==CReplayManager::Result::Frame);
        CHECK(reader.PlaybackInput().rifle==word);
        ms+=20;
    }
    auto file=std::filesystem::temp_directory_path()/"fsw-rifle-test.pad";
    input::Recorder recorder;
    CHECK(recorder.open(file,50,true));
    input::InputFrame frame;
    frame.rifle=shot;
    recorder.add(1,frame);
    recorder.add(2,{});
    recorder.close();
    input::Replay replay;
    CHECK(replay.open(file) && replay.at(1).rifle==shot && !replay.at(2).rifle);
    // The place that the hand points at (platform/point_input.h) beside the rifle, on the tape and in the file
    {
        using input::point::pack;
        const uint64_t places[]={0,pack({4,-.15f,336}),pack({4,-.15f,336}),pack({-812.5f,30,1.25f}),0,0,pack({0,0,0}),0};
        const uint32_t rifles[]={0,0,base,shot,base,0,0,0};
        CReplayManager with,without,back;
        with.StartRecording(random);
        without.StartRecording(random);
        for (unsigned i=0;i<std::size(places);++i) {
            game::CInputMapManager::ReplayInput pad;
            pad.rifle=rifles[i];
            CHECK(without.UpdateRecord(20,20*(i+1),random) && without.RecordInput(pad,true,true));
            pad.point=places[i];
            CHECK(with.UpdateRecord(20,20*(i+1),random) && with.RecordInput(pad,true,true));
        }
        with.Freeze();
        without.Freeze();
        CHECK(with.Save(160).size()>=without.Save(160).size());
        CHECK(back.StartPlayback(with.Save(160),random));
        for (unsigned i=0;i<std::size(places);++i) {
            CHECK(back.ReadFrame(20*i,random)==CReplayManager::Result::Frame);
            CHECK(back.PlaybackInput().point==places[i] && back.PlaybackInput().rifle==rifles[i]);
        }
        CHECK(recorder.open(file,60,true));
        frame.point=places[1];
        recorder.add(1,frame);
        recorder.add(2,{});
        recorder.close();
        CHECK(replay.open(file) && replay.vblankRate()==60 && replay.at(1).point==places[1] && replay.at(1).rifle==shot && !replay.at(2).point);
        // A file of the version before (the rifle's word alone) still reads
        std::vector<uint8_t> bytes{'F','S','W','I','N','P','U','T'};
        const auto word=[&](uint32_t v) { for (int i=0;i<4;++i) bytes.push_back(uint8_t(v>>8*i)); };
        const auto body=input::SerializeFrame({});
        word(3), word(uint32_t(body.size()+4)), word(60), word(7);
        bytes.insert(bytes.end(),body.begin(),body.end());
        word(shot);
        std::ofstream(file,std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
        CHECK(replay.open(file) && replay.at(7).rifle==shot && !replay.at(7).point);
    }
    std::filesystem::remove(file);

    using namespace game;
    auto* ai=CAIManager::Get();
    coop::Configure(coop::Mode::Online);
    CSoldier body;
    auto* actor=ai->NewSoldier(123,&body,1,0);
    ai->AddSoldier(actor,kTeam0);
    body.aiSoldier=actor;
    CWeapon gun;
    CInven reserve;
    body.ShareInven(&reserve);
    reserve.SetQuantity(0,60);
    body.weapons[0]=&gun;
    gun.owner=&body;
    gun.clipSize=30;
    auto order=coop::EncodeRifle(123,base);
    CHECK(!coop::Dispatch(order+"x") && !coop::Dispatch(coop::EncodeRifle(123,base|fire)));
    {
        coop::PlayerScope partner(coop::Player::Two);
        CHECK(!coop::Dispatch(order));
    }
    CHECK(coop::Dispatch(order) && rifle::manualReload(gun));
    CHECK(gun.OutOfAmmo() && gun.UseBulletAmmo(nullptr)==CWeapon::RoundUse::empty);
    CHECK(reserve.GetQuantity(0)==60);
    auto change=coop::EncodeRifle(123,base|reload);
    actor->team->flags200|=0x200;
    body.idleReq=4;
    CHECK(coop::Dispatch(change) && !gun.clip);
    body.idleReq=1;
    actor->team->flags200&=~0x200;
    CHECK(coop::Dispatch(change) && !gun.clip);
    actor->team->flags200|=0x200;
    // (a grenade in his hand keeps him from it, an order to fire doesn't)
    CAISoldierGrenadeAction throws;
    throws.flags=0;
    actor->actions.push_back(&throws);
    CHECK(coop::Dispatch(change) && !gun.clip);
    actor->actions.clear();
    CAISoldierPointFireAction ordered;
    ordered.flags=0;
    actor->actions.push_back(&ordered);
    auto* script=script::CScriptManager::Get();
    script->locksOn=true;
    script->LockInput(script::kActTargetPress,true);
    CHECK(coop::Dispatch(change) && !gun.clip);
    script->locksOn=false;
    CHECK(coop::Dispatch(change) && gun.clip==30 && reserve.GetQuantity(0)==30);
    CHECK(coop::Dispatch(change) && reserve.GetQuantity(0)==30);
    actor->actions.clear();
    CHECK(coop::Dispatch(coop::EncodeRifle(0,0)) && !rifle::manualReload(gun));
    gun.clip=0;
    CHECK(gun.UseBulletAmmo(nullptr)==CWeapon::RoundUse::reloaded && gun.clip==30);
    ai->Reset();
}
