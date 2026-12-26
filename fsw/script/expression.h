#pragma once
// The script system's expressions (C:/FSW/FSW/Script/CScriptTrigger.cpp, SLES_531.14):
//   CExpression 0x2f3898: flags +0x10 = bit 31 enabled, bit 30 value, bits 15..29 update references, bits 0..14 the
//     reference count (here: shared_ptr). Evaluate 0x4cea38 = enabled && value; Update 0x4cea50 returns the value
//     (a leaf trigger's Update recomputes it); AddUpdateRef 0x4cea88 (the first reference sets the value from
//     Update(0)); RemUpdateRef 0x4ceb10; IsEnabled 0x4cec20 / IsDisabled 0x4cec30 (= !IsEnabled);
//     Enable 0x2f3b48 (flag + the script manager's enabled list, at its tail, value = Update(0)) / Disable 0x2f3c40.
//   CExpAnd / CExpOr / CExpNot (0x4ced60.. / 0x4cf508.. / 0x4cfcc0..): Evaluate and IsEnabled over the children,
//     AddUpdateRef / RemUpdateRef also on the children; built enabled (bit 31) by CCondition's operators
//     (0x2f4198 &&, 0x2f4268 ||, 0x2f44d8 !), not on the enabled list.
//   CTrigger (CLoadSave + CExpression* +0x10) and CCondition (CExpression*) are handles: here both are CCondition.
// The script manager updates every enabled expression that has update references (CScriptManager::Update 0x2ee900).
#include <cstdint>
#include <memory>

#include "scene/scene_math.h"

namespace fsw::game { class CAISoldier; }

namespace fsw::script {

// QoL, no counterpart in the original: what a player does to make a trigger true (script/player_goals.h)
struct PlayerGoal {
    enum Kind { None, Press, Team, Cursor, Stand, Down, Aim, Look, SoldierView, Gps, GrenadeCursor, TargetCursor,
                SupportCursor, Bound, Support, Lift, Aid, TeamView, Wait } kind = None;
    scene::Vec3 pos{};
    int number = 0;       // Press: the TUIActionID; Team, Bound: the team
    uint32_t name = 0;    // Down: the prop's; Stand: the box's
    const game::CAISoldier* actor = nullptr;
    const class CCursorLocatorTrigger* waypoint = nullptr;  // Cursor: whose place it is
};

class CExpression : public std::enable_shared_from_this<CExpression> {
public:
    virtual ~CExpression() = default;
    virtual const char* Name() const { return "CExpression"; }
    virtual PlayerGoal Goal() const { return {}; }
    virtual bool Evaluate() const { return enabled && value; }
    virtual bool Update(float) { return value; }
    virtual void AddUpdateRef();
    virtual void RemUpdateRef() { --updateRefs; }
    virtual bool IsEnabled() const { return enabled; }
    bool IsDisabled() const { return !IsEnabled(); }
    void Enable();
    void Disable();
    void Set(bool v) { value = v; }

    bool enabled = false;  // bit 31
    bool value = false;    // bit 30
    int updateRefs = 0;    // bits 15..29
};
using ExprPtr = std::shared_ptr<CExpression>;

class CExpAnd : public CExpression {
public:
    CExpAnd(ExprPtr l, ExprPtr r) : left(std::move(l)), right(std::move(r)) { enabled = true; }
    const char* Name() const override { return "CExpAnd"; }
    bool Evaluate() const override { return left->Evaluate() && right->Evaluate(); }
    void AddUpdateRef() override;
    void RemUpdateRef() override;
    bool IsEnabled() const override { return left->IsEnabled() && right->IsEnabled(); }
    ExprPtr left, right;  // +0x14 / +0x18
};

class CExpOr : public CExpression {
public:
    CExpOr(ExprPtr l, ExprPtr r) : left(std::move(l)), right(std::move(r)) { enabled = true; }
    const char* Name() const override { return "CExpOr"; }
    bool Evaluate() const override { return left->Evaluate() || right->Evaluate(); }
    void AddUpdateRef() override;
    void RemUpdateRef() override;
    bool IsEnabled() const override { return left->IsEnabled() || right->IsEnabled(); }
    ExprPtr left, right;
};

class CExpNot : public CExpression {
public:
    explicit CExpNot(ExprPtr c) : child(std::move(c)) { enabled = true; }
    const char* Name() const override { return "CExpNot"; }
    bool Evaluate() const override { return !child->Evaluate(); }
    void AddUpdateRef() override;
    void RemUpdateRef() override;
    bool IsEnabled() const override { return child->IsEnabled(); }
    ExprPtr child;  // +0x14
};

// CTrigger / CCondition: a counted handle on an expression (null when nothing was assigned yet).
struct CCondition {
    ExprPtr e;
    CCondition() = default;
    explicit CCondition(ExprPtr p) : e(std::move(p)) {}
    explicit operator bool() const { return e != nullptr; }
    CExpression* get() const { return e.get(); }
};
using CTrigger = CCondition;

CCondition operator&&(const CCondition& a, const CCondition& b);
CCondition operator||(const CCondition& a, const CCondition& b);
CCondition operator!(const CCondition& a);

// The leaves' CreateTrigger: new T(args), Enable(), the handle.
template <class T, class... A>
CTrigger CreateTrigger(A&&... args) {
    auto p = std::make_shared<T>(std::forward<A>(args)...);
    p->Enable();
    return CTrigger(p);
}

}  // namespace fsw::script
