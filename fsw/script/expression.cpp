#include "script/expression.h"

#include "script/script_manager.h"

namespace fsw::script {

// 0x4cea88
void CExpression::AddUpdateRef() {
    if (++updateRefs == 1) Set(Update(0.0f));
}

// 0x2f3b48
void CExpression::Enable() {
    if (enabled) return;
    enabled = true;
    CScriptManager::Get()->EnableExpression(this);
    value = Update(0.0f);
}

// 0x2f3c40
void CExpression::Disable() {
    if (!enabled) return;
    enabled = false;
    CScriptManager::Get()->DisableExpression(this);
}

// 0x4cee98 / 0x4cef50
void CExpAnd::AddUpdateRef() {
    CExpression::AddUpdateRef();
    left->AddUpdateRef();
    right->AddUpdateRef();
}
void CExpAnd::RemUpdateRef() {
    left->RemUpdateRef();
    right->RemUpdateRef();
    --updateRefs;
}

// 0x4cf648 / 0x4cf700
void CExpOr::AddUpdateRef() {
    CExpression::AddUpdateRef();
    left->AddUpdateRef();
    right->AddUpdateRef();
}
void CExpOr::RemUpdateRef() {
    left->RemUpdateRef();
    right->RemUpdateRef();
    --updateRefs;
}

// 0x4cfda8 / 0x4cfe48
void CExpNot::AddUpdateRef() {
    CExpression::AddUpdateRef();
    child->AddUpdateRef();
}
void CExpNot::RemUpdateRef() {
    child->RemUpdateRef();
    --updateRefs;
}

// 0x2f4198 / 0x2f4338 (CTrigger has the same layout here)
CCondition operator&&(const CCondition& a, const CCondition& b) {
    return CCondition(std::make_shared<CExpAnd>(a.e, b.e));
}
// 0x2f4268 / 0x2f4408
CCondition operator||(const CCondition& a, const CCondition& b) {
    return CCondition(std::make_shared<CExpOr>(a.e, b.e));
}
// 0x2f44d8
CCondition operator!(const CCondition& a) { return CCondition(std::make_shared<CExpNot>(a.e)); }

}  // namespace fsw::script
