#include "fswth/script/triggers/CCursorLocatorTrigger.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CCursorLocatorTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CCursorLocatorTrigger::CreateInstance, "CCursorLocatorTrigger");

CTrigger CCursorLocatorTrigger::CreateTrigger(CRC crcLocator, float fDistance) {
    return CTrigger(new CCursorLocatorTrigger(CScriptManager::Get().GetLocator(crcLocator), fDistance,
            CAICellmap::POS_NOORDER));
}

CTrigger CCursorLocatorTrigger::CreateTrigger(CLocator *pLocator, float fDistance, CAICellmap::TPosCode formation) {
    return CTrigger(new CCursorLocatorTrigger(pLocator, fDistance, formation));
}

CCursorLocatorTrigger::CCursorLocatorTrigger(CLocator *pLocator, float fDistance, CAICellmap::TPosCode formation)
    : CTriggerExpression(true), _desiredFormation(formation), _pLocator(pLocator),
      _fDistanceSq(fDistance * fDistance), _fUpdateTime(),
      _bLastReturned() {
    ZeroVector3 circlePositions[5];
    int count = 4;
    CAITeam *pTeam = HUDFacade::GetCurrentTeam();
    CAIManager::Get()._LiveFormation.Extract(pTeam->FindHandle(), pLocator->_position, circlePositions, count);
    _vRExpectedPos = circlePositions[0];
    _vGExpectedPos = circlePositions[1];
    _vARExpectedPos = circlePositions[2];
    _vTLExpectedPos = circlePositions[3];

    const auto find = [](CRC team, CAISoldier::TRole role) -> CAISoldier * {
        const CEntityScript *pScript = CEntityScript::FindEntityScriptByID(CHumanScript::FindEntityIDByRole(role,
                team));
        return pScript ? static_cast<CAISoldier *>(pScript->_pActor) : nullptr;
    };
    const CRC alpha = CFactionManager::Get().GetLocalAlpha(), bravo = CFactionManager::Get().GetLocalBravo();
    _pAlphaTLSoldier = find(alpha, CAISoldier::ROLE_TEAMLEADER);
    _pAlphaARSoldier = find(alpha, CAISoldier::ROLE_AUTORIFLEMAN);
    _pAlphaRSoldier = find(alpha, CAISoldier::ROLE_RIFLEMAN);
    _pAlphaGSoldier = find(alpha, CAISoldier::ROLE_GRENADIER);
    _pBravoTLSoldier = find(bravo, CAISoldier::ROLE_TEAMLEADER);
    _pBravoARSoldier = find(bravo, CAISoldier::ROLE_AUTORIFLEMAN);
    _pBravoRSoldier = find(bravo, CAISoldier::ROLE_RIFLEMAN);
    _pBravoGSoldier = find(bravo, CAISoldier::ROLE_GRENADIER);
}

void CCursorLocatorTrigger::Clear() {
    _pLocator = nullptr;
    _fDistanceSq = 0.0f;
}

bool CCursorLocatorTrigger::Update(float fDelta) {
    constexpr float interval = 0.3f;
    _fUpdateTime += fDelta;
    if (!_pLocator) {
        _bLastReturned = false;
        return false;
    }
    if (_fUpdateTime < interval)
        return _bLastReturned;
    _fUpdateTime -= interval;
    if (CScriptManager::Get()._CatchButton == CScriptManager::BUTTON_MOVEORDER)
        return _bLastReturned;

    ZeroVector3 circlePositions[5];
    int count = 4;
    ZeroVector3 cursor;
    if (!player_view::Any([&](const player_view::View &view) {
            CAITeam *pTeam = view.GetTeam();
            if (!pTeam)
                return false;
            cursor = view.cursorPos;
            CAIManager::Get()._LiveFormation.Extract(pTeam->FindHandle(), cursor, circlePositions, count);
            return DistanceSq2D(circlePositions[0], _vRExpectedPos) <= _fDistanceSq &&
                   DistanceSq2D(circlePositions[1], _vGExpectedPos) <= _fDistanceSq &&
                   DistanceSq2D(circlePositions[2], _vARExpectedPos) <= _fDistanceSq &&
                   DistanceSq2D(circlePositions[3], _vTLExpectedPos) <= _fDistanceSq;
        }, player_view::CURSOR)) {
        _bLastReturned = false;
        return false;
    }
    if (_desiredFormation != CAICellmap::POS_NOORDER) {
        CAICellmap::TPosCode code = {};
        CAICellmap::Get().GetEdgeDataNearPoint(cursor, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                &code,
                nullptr, nullptr);
        if (code != _desiredFormation)
            return false;
    }
    _bLastReturned = true;
    return true;
}

void CCursorLocatorTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    CAISoldier **soldiers[] = {&_pAlphaTLSoldier, &_pAlphaARSoldier, &_pAlphaRSoldier, &_pAlphaGSoldier,
            &_pBravoTLSoldier,
            &_pBravoARSoldier, &_pBravoRSoldier, &_pBravoGSoldier};
    switch (pass) {
    case LSP_LINK_SAVE:
        for (CAISoldier **ppSoldier : soldiers)
            SavePtr(pStream, *ppSoldier);
        break;
    case LSP_LINK_LOAD:
        for (CAISoldier **ppSoldier : soldiers)
            *ppSoldier = static_cast<CAISoldier *>(LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteCRC(_pLocator->_crcName);
        pStream->WriteF32(_fDistanceSq);
        pStream->WriteVector3(_vTLExpectedPos);
        pStream->WriteVector3(_vARExpectedPos);
        pStream->WriteVector3(_vRExpectedPos);
        pStream->WriteVector3(_vGExpectedPos);
        pStream->WriteF32(_fUpdateTime);
        pStream->WriteBit(_bLastReturned);
        break;
    case LSP_LOAD:
        _pLocator = CScriptManager::Get().GetLocator(pStream->ReadCRC());
        _fDistanceSq = pStream->ReadF32();
        _vTLExpectedPos = pStream->ReadVector3();
        _vARExpectedPos = pStream->ReadVector3();
        _vRExpectedPos = pStream->ReadVector3();
        _vGExpectedPos = pStream->ReadVector3();
        _fUpdateTime = pStream->ReadF32();
        _bLastReturned = pStream->ReadBit();
        break;
    default: break;
    }
}

CCursorLocatorTrigger::CCursorLocatorTrigger()
    : CTriggerExpression(true), _desiredFormation(), _pLocator(), _vTLExpectedPos(), _vARExpectedPos(),
      _vRExpectedPos(), _vGExpectedPos(),
      _fDistanceSq(), _fUpdateTime(), _bLastReturned(), _pAlphaTLSoldier(), _pAlphaARSoldier(), _pAlphaGSoldier(),
      _pAlphaRSoldier(), _pBravoTLSoldier(), _pBravoARSoldier(), _pBravoGSoldier(), _pBravoRSoldier() {}  // inlined

CExpression *CCursorLocatorTrigger::CreateInstance(CBitStream *pStream) {
    return new CCursorLocatorTrigger();
}

CRC CCursorLocatorTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CCursorLocatorTrigger::GetDebugName() const {
    return "CCursorLocatorTrigger";
}

}  // namespace fswth
