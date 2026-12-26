#include "fswth/script/behaviors/scriptbehaviors/CActivateTalkBubble.h"

#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CManualTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateTalkBubble> g_CActivateTalkBubble("[CActivateTalkBubbleDescriptor]");
[[maybe_unused]] static CRC crcOnActivate = RegisterScriptAction<CActivateTalkBubble>(&CActivateTalkBubble::OnActivate, CRC("CActivateTalkBubble::OnActivate"));

CActivateTalkBubble::CActivateTalkBubble() {
    _bUseTriggerList = false;
    _crcTriggerToSet = CRC();
    _crcName = CRC();
    _bCinematic = false;
    _crcCinematic = CRC();
    _bBravoCinematic = false;
    _crcBravoCinematic = CRC();
    _bCinematicMode = false;
}

bool CActivateTalkBubble::OnActivate() {
    AddInteraction("talk", _crcName);
    return false;
}

void CActivateTalkBubble::OnActivate(bool) {
    if (_bUseTriggerList)
        _tActivationTrigger = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    else
        _tActivationTrigger = CManualTrigger::CreateTrigger(true, true, CRC());
    CreateScriptAction(this, crcOnActivate, _tActivationTrigger, 0.0f);
}

void CActivateTalkBubble::AddInteraction(const char *name, CRC character) {
    MovementCursor().AddInteraction(name, character, this);
    const size_t size = std::strlen(name) + 1;
    Interaction interaction;
    interaction.name = new char[size];
    std::memcpy(interaction.name, name, size);
    interaction.character = character;
    _interactionList.Append(interaction);
}

void CActivateTalkBubble::DelInteraction(const char *name) {
    MovementCursor().DelInteraction(name);
    for (auto *node = _interactionList.GetLast(); node; node = node->prev) {
        if (std::strcmp(node->info.name, name))
            continue;
        delete[] node->info.name;
        _interactionList.Remove(node);
        return;
    }
}

void CActivateTalkBubble::OnCinematic(CRC, CRC) {
    DelInteraction("talk");
    CManualTrigger::SetManualTrigger(_crcTriggerToSet, true, CRC());
    // The original then looks for the team leader who talks and does nothing with him.
    if (_bCinematic && CScriptManager::Get()._IHateWaiting > 0)
        CScriptManager::Get()._IHateWaiting--;
}

void CActivateTalkBubble::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("UseTriggerList", sToken))
        _bUseTriggerList = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Trigger", sToken))
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
    else if (!str::CompareNoCase("UnitName", sToken))
        _crcName = GetCRC(buf);
    else if (!str::CompareNoCase("TriggerToSet", sToken))
        _crcTriggerToSet = GetCRC(buf);
    else if (!str::CompareNoCase("bCinematic", sToken))
        _bCinematic = GetInt(buf) == 1;
    else if (!str::CompareNoCase("crcCinematic", sToken))
        _crcCinematic = GetCRC(buf);
    else if (!str::CompareNoCase("bBravoCinematic", sToken))
        _bBravoCinematic = GetInt(buf) == 1;
    else if (!str::CompareNoCase("crcBravoCinematic", sToken))
        _crcBravoCinematic = GetCRC(buf);
    else if (!str::CompareNoCase("bCinematicMode", sToken))
        _bCinematicMode = GetInt(buf) == 1;
}

CScriptAction *CActivateTalkBubble::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

bool Interaction::operator==(const Interaction o) const {
    return name == o.name && character == o.character;
}

}  // namespace fswth
