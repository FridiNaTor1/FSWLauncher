#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

[[maybe_unused]] static uint32_t g_RelevanceRecursionDepth;

CMemberStatus::CMemberStatus() {
    _bIsFlanked = false;
    _bCanReactToGrenades = false;
    _bIsInHoldArea = false;
    _bIsGrenadeDetected = false;
}

CMemberGoal::CMemberGoal() {
    _pMember = nullptr;
    _pParent = nullptr;
    _pRelevantChild = nullptr;
}

CMemberGoal::~CMemberGoal() {
    _childGoals.DeleteAll();
}

float CMemberGoal::Relevance(CMemberStatus &status) {
    // The first child that wants anything at all wins.
    _pRelevantChild = nullptr;
    float fMaxRelevance = 0.0f;
    g_RelevanceRecursionDepth++;
    for (auto *pNode = _childGoals.first; pNode && !_pRelevantChild; pNode = pNode->next) {
        const float fChildRelevance = pNode->info->Relevance(status);
        if (fChildRelevance > fMaxRelevance) {
            _pRelevantChild = pNode->info;
            fMaxRelevance = fChildRelevance;
        }
    }
    g_RelevanceRecursionDepth--;
    return fMaxRelevance;
}

void CMemberGoal::Execute() {
    if (_pRelevantChild)
        _pRelevantChild->Execute();
}

void CMemberGoal::Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) {
    _pMember = pMember;
    _pParent = pParent;
}

}  // namespace fswth
