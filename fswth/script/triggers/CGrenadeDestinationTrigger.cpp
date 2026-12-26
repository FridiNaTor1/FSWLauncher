#include "fswth/script/triggers/CGrenadeDestinationTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CGrenadeDestinationTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CGrenadeDestinationTrigger::CreateInstance, "CGrenadeDestinationTrigger");

CTrigger CGrenadeDestinationTrigger::CreateTrigger(CRC crcAreaTrigger) {
    return CTrigger(new CGrenadeDestinationTrigger(crcAreaTrigger));
}

CGrenadeDestinationTrigger::CGrenadeDestinationTrigger(CRC cName)
    : CTriggerExpression(true), _pScriptData(CScriptManager::Get().GetScriptTrigger(cName)), _cParserName(cName) {}

void CGrenadeDestinationTrigger::Clear() {
    _pScriptData = nullptr;
    _cParserName = 0;
}

bool CGrenadeDestinationTrigger::Update(float fDelta) {
    return _pScriptData && player_view::Any([&](const player_view::View &view) {
        return static_cast<CBoxTriggerParser *>(_pScriptData)->PointInside(view.grenadePos);
    }, player_view::GRENADE);
}

void CGrenadeDestinationTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: pStream->WriteCRC(_cParserName); break;
    case LSP_LOAD:
        _cParserName = pStream->ReadCRC();
        _pScriptData = CScriptManager::Get().GetScriptTrigger(_cParserName);
        break;
    default: break;
    }
}

CGrenadeDestinationTrigger::CGrenadeDestinationTrigger()
    : CTriggerExpression(true), _pScriptData(), _cParserName() {}  // inlined

CExpression *CGrenadeDestinationTrigger::CreateInstance(CBitStream *pStream) {
    return new CGrenadeDestinationTrigger();
}

CRC CGrenadeDestinationTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CGrenadeDestinationTrigger::GetDebugName() const {
    return "CGrenadeDestinationTrigger";
}

}  // namespace fswth
