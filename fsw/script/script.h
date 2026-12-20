#pragma once
// CScript (C:/FSW/FSW/Script/CScript.cpp, SLES_531.14) and its factory:
//   CScript::CreateScript 0x2e9a80 (CBaseFactoryT<CScript, CScriptDescriptor>::CreateObject 0x3074b8 by the name CRC;
//     the descriptor {+0 name CRC, +4 actor, +8 active at the start}), CScript 0x2e9af0, InitInstance 0x2e9ba0 (+4 the
//     CRC, +0xc4 the active flag, OnCreate (vtable 0x104), CScriptManager::AttachScript), SetActive 0x4cdc30 (vtable
//     0xd4: a change to true runs OnPreActivate 0x4cdbc0 -> OnActivate(true); a change to false only clears +0xc5),
//   PlaySoundControlled 0x2e9e78, PositionEventCamera 0x2eb320 / ActivateEventCamera 0x2eb408 / RestoreCamera
//     0x2eb558 (the event camera, camera 2, pushed over the main camera; restored with the main camera taking the
//     event camera's matrix), EnableInput 0x2ea500, DisableBorders 0x2eb680.
//   CMissionScript (0x2e2c50..): Setup 0x2e31a0, OnActivate 0x2e3230 (Setup (vtable 0x13c), the intro camera
//     locators, the casualty triggers, OnIntroText).
// A chapter DLL registers its scripts by name at load (fsw/main/dllreg.h); the port's modules call RegisterScript.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "scene/scene_math.h"
#include "script/expression.h"
#include "script/script_manager.h"

namespace fsw::render {
class DisplayList;
struct FrameLayout;
}  // namespace fsw::render

namespace fsw::game {
class CAISoldier;
class CSoldier;
}  // namespace fsw::game

namespace fsw::script {

struct ScriptCallback;

class CScript {
public:
    bool StartActorBehavior(game::CAISoldier* actor, uint32_t key, int waypoint = -1, uint32_t method = 0);
    // the behaviour's Setup (CBehavior vtable 0x13c): COpforBehavior::Setup 0x2db170 (SwapWeapon, +0x98 bit 17,
    // SetThreatMask) and CStatic::Setup 0x2ce1e8 (SetupRPG); CBehavior::Setup 0x2dd5c0 itself only finds the unit.
    // Run by OnActivate 0x2dd170 on the first activation and by CBehavior::LoadSave 0x2dce50 on every load
    void SetupBehavior(game::CAISoldier* actor, const game::LevelActorMove& move);
    // the key of a behaviour's OnDetectGrenade action (kept apart from the behaviour's own actions)
    static uint32_t DetectGrenadeKey(const game::CAISoldier* actor);
    static uint32_t AvoidProximityKey(const game::CAISoldier* actor);
    void Action(const ScriptCallback& cb, const CCondition& cond, float delay = 0.0f);
    virtual ~CScript() = default;
    virtual const char* Name() const = 0;
    virtual void SetActive(bool on);                 // vtable 0xd4
    virtual void OnPreActivate(bool on) { OnActivate(on); }
    virtual void OnActivate(bool) {}         // vtable 0x10c
    virtual void OnCreate() {}               // vtable 0x104
    virtual void OnRender() {}               // vtable 0x11c
    // Checkpoints: a script whose actions queued after the activation pass are saved by owner and callback; on load
    // ResumeActions (once per script, after the initial actions and the manual triggers are restored) queues them
    // again from the script's own state
    virtual bool ResumesActions() const { return false; }
    virtual void ResumeActions() {}

    // CreateScriptAction<T>(this, CalcStrCRC("T::Method"), cond, delay)
    template <class T>
    void CreateAction(int (T::*fn)(), const char* name, const CCondition& cond, float delay = 0.0f);
    template <class T>
    void KillAction(int (T::*)(), const char* name, bool all);

    static void ShowText(const char16_t* text, float duration, uint32_t colour, int x = 0, int y = 0);
    static void UpdateText(float dt);
    static void RenderText(render::DisplayList& list);
    static void ResetPresentation();
    void StartMovie(const char* stream = nullptr);
    static uint32_t MovieStream();
    static bool IsFakeMovie();  // 0x2ea338
    static bool IsMoviePlaying();  // 0x2ea340
    static void MovieDone();
    virtual void OnMovieDone() {}
    static void PlaySoundControlled(uint32_t cue);
    static bool PositionEventCamera(const scene::Vec3& pos, const scene::Vec3& target, float time);
    static bool ActivateEventCamera();
    static void RestoreCamera(bool takeMatrix);
    static void SetBorders(bool visible, bool animate = true);
    static bool BordersVisible();
    static void UpdateBorders(float dt);
    static void RenderBorders(render::DisplayList& list, const render::FrameLayout& layout);
    // the script fade (CScript::_FadeAmount / _FadeDelta): FadeIn 0x2eba98, FadeOut 0x2ebac0, FadeSet 0x2ebae0,
    // UpdateFade 0x2ebb28, RenderFade 0x2ebbb0 (black over the whole frame at the amount's opacity)
    static void FadeIn(float rate);
    static void FadeOut(float rate);
    static void FadeSet(float amount);
    static float FadeDelta();
    static float FadeAmount();
    static void UpdateFade(float dt);
    static void RenderFade(render::DisplayList& list, const render::FrameLayout& layout);

    uint32_t crc = 0;            // +4
    bool activeAtStart = false;  // +0xc4
    bool active = false;         // +0xc5

private:
    void FinishPatrol(game::CAISoldier* actor, const game::LevelActorMove& move, const CPath& path);
    void AdvancePatrol(game::CAISoldier* actor, uint32_t key, int index, float delay);
    void WatchPatrol(game::CAISoldier* actor, const game::LevelActorMove& move, int index);
    void ArrivedOnPatrol(game::CAISoldier* actor, const game::LevelActorMove& move, int index);
    void NextPatrolPoint(game::CAISoldier* actor, uint32_t key, int index);
    void StartFixedWeapon(game::CAISoldier* actor, const game::LevelActorMove& move);
    bool StartStatic(game::CAISoldier* actor, const game::LevelActorMove& move);
    bool StartBehaviorBody(game::CAISoldier* actor, uint32_t key, int waypoint, uint32_t method);
    void SetupOpforWeapon(game::CAISoldier* actor, const game::LevelActorMove& move);
    void ArmDetectGrenade(game::CAISoldier* actor, const game::LevelActorMove& move, std::function<void()> done);
    void ArmAvoidProximity(game::CAISoldier* actor, const game::LevelActorMove& move, std::function<void()> done);
};

uint32_t ActionCRC(const char* name);  // CalcStrCRC, kept in the inverse table for the logs

template <class T>
void CScript::CreateAction(int (T::*fn)(), const char* name, const CCondition& cond, float delay) {
    T* self = static_cast<T*>(this);
    CScriptManager::Get()->CreateScriptAction(this, ActionCRC(name), [self, fn]() { return (self->*fn)(); }, cond,
                                              delay);
}

template <class T>
void CScript::KillAction(int (T::*)(), const char* name, bool all) {
    CScriptManager::Get()->KillScriptAction(this, ActionCRC(name), all);
}

// The script factory (CObjectFactoryT nodes on CBaseFactoryT<CScript, CScriptDescriptor>::_List)
using ScriptFactory = std::unique_ptr<CScript> (*)();
void RegisterScript(const char* name, ScriptFactory f);
void UnregisterScript(const char* name);
// CScript::CreateScript(crc, crc, 0, active): the new script attached to the manager (null for an unknown name)
CScript* CreateScript(uint32_t crc, bool active);

// CHumanScript::SetActive (0x2e1d38) also runs during the manager's
// activation pass, in level load order.
// `scriptClass`: the soldier's script class CRC (WLDSoldier +0x5c). CNPCScript::Setup 0x2e7f38 (CNPCScript and
// CNPCCinematic): a soldier without a team gets +0x98 bit 17 set and bit 18 cleared; CNPCCinematic::Setup 0x2e7de0
// then makes it invincible and harmless (SetInvincibility(true), SetInflictsDamage(false)).
void AttachHumanScript(game::CAISoldier* actor, bool activeAtStart, uint32_t scriptClass = 0);

// CHumanScript (an entity script on a soldier): SetActive 0x2e1d38 runs the human's Activate (vtable 0x20c) or
// DeActivate (0x214) on a change, then CScript::SetActive
class CHumanScript : public CScript {
public:
    explicit CHumanScript(game::CAISoldier* actor) : m_actor(actor) {}
    const char* Name() const override { return "CHumanScript"; }
    void SetActive(bool on) override;
    game::CAISoldier* Actor() const { return m_actor; }

private:
    game::CAISoldier* m_actor;
};
// A chapter DLL's own entity script classes (CObjectFactoryT<CScript, CScriptDescriptor, T>, e.g. Chapter6's
// HandWaver): AttachHumanScript makes the soldier's script from the factory registered under its class name
using HumanScriptFactory = std::unique_ptr<CHumanScript> (*)(game::CAISoldier* actor);
void RegisterHumanScript(const char* name, HumanScriptFactory f);
void UnregisterHumanScript(const char* name);
void SetHumanActive(game::CAISoldier* actor, bool on);

// The entity scripts' lookups (ScriptID::_NameIdTree by the name CRC, CHumanScript::FindCharacterIDByRole
// 0x2df548: role 5 the squad leader, else CAITeam::FindSoldierByRole(role, true) of the team named `teamCrc`)
game::CAISoldier* FindEntityByName(const char* name);
game::CAISoldier* FindCharacterByRole(int role, uint32_t teamCrc);
// CHumanScript::SetInitialPosition / SetInitialOrientation (the soldier's vtable 0x114 CSoldier::SetInitialPosition
// 0x11b0a8, 0x11c CSoldier::SetInitialOrientation 0x11b1e8)
void SetInitialPosition(game::CAISoldier* s, const scene::Vec3& p);
void SetInitialOrientation(game::CAISoldier* s, const scene::Vec3& dir);

// The scripted fire (CHumanScript; the lessons' OPFOR fire, e.g. Lesson1::OFFire 0x1ddb440):
// HumanKillAIActions: CHumanScript::KillAIActions 0x2dfa90 / 0x2e24a8 (the actor's KillActions)
void HumanKillAIActions(game::CAISoldier* s);
// CHumanScript::PlayAnimation 0x2e1a88 (and the EntityID form 0x2e2110): `kill`: the actor's AI actions killed first;
// a CAISoldierAnimAction (rate 1) for the custom clip from the current idle posture to `posture` (-1: the current
// one), turning to `facing` first when given, added to the AI manager; false when its Setup refuses
bool HumanPlayAnimation(game::CAISoldier* s, const char* clip, int posture, const scene::Vec3* facing, bool kill);
bool MoveAndPath(game::CAISoldier* s, const CSpawnLocator* locator, int move, int idle);
// HumanGenerateTargetPointFromRay: CHumanScript::GenerateTargetPointFromRay 0x2e1f90 (CAITeamFireAction's, the y
// kept raw, no characters, 100 m)
scene::Vec3 HumanGenerateTargetPointFromRay(const scene::Vec3& from, const scene::Vec3& dir);
// 0x2e1210 passes the descriptor's original point to the action.
bool HumanProneFire(game::CAISoldier* s, const scene::Vec3& target);
// The chapter scripts' CProjectileManager::FireRPG 0x191bf8 call (Chapter3_1::OnShootAtTank 0x1e3cee8,
// Chapter6_2::FireMissile 0x1e42c50): Alpha's team leader (FindCharacterIDByRole(4, Alpha)) as the shooter, the
// RPG master's "projectile" object (GetGrenadeMaster(6) +0x11c) as the round's model, flying from `start` to `end`.
// Returns the master's projectile world position (the template object), or `start` without one
scene::Vec3 ScriptFireRPG(const scene::Vec3& start, const scene::Vec3& end);
// HumanLowCoverFire: CHumanScript::LowCoverFire 0x2e0cd0 (point, hold fire, the burst count (-1 unlimited), the
// point regenerated from the eye ray): the actor's actions killed, a path to his snapped feet position when he is not
// on it, then a CAISoldierCoverFireAction from there (the RPG item when the RPG is in hand). false: not set up
bool HumanLowCoverFire(game::CAISoldier* s, scene::Vec3 point, bool hold, int count, bool fromPath);
// HumanPointFire: CHumanScript::PointFire 0x2e0698 / 0x2e22d8 (standing, point mode, the refire wait, the fire sector
// cone (null: none), the fire request count (-1 unlimited), fire at the point): the actor's actions killed, the point
// regenerated from his eye towards `target`, a CAISoldierPointFireAction added (bullet 1 or 2 for suppression, start 0). false: not set up
bool HumanPointFire(game::CAISoldier* s, const scene::Vec3& target, bool standing = false, bool pointMode = false,
                    float refire = 0.0f, const float* cone = nullptr, int count = -1, bool fireAtPoint = false,
                    bool suppress = false);
// HumanSuppressiveFire: CHumanScript::SuppressiveFire 0x2e0918 / 0x2e2368 (point mode, refire wait, fire request
// count, fire at the point, fire sector cone): PointFire's action standing (Setup's t0 = 1), suppressive bullets,
// the ammunition check, and always the cone (Setup's t3 is the address of the last argument). Every PAL caller but
// CFixedWeapon passes the cone as 0.0 (f13 copied from f12 in the call's delay slot)
bool HumanSuppressiveFire(game::CAISoldier* s, const scene::Vec3& target, bool pointMode = true, float refire = 0.0f,
                          int count = -1, bool fireAtPoint = false, float cone = 0.0f);

}  // namespace fsw::script
