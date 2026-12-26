#include "fswth/utility/CRealtimeTuner.h"

#include <cstdio>

#include "fswth/libraries/input/Input.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/runtime/strings.h"

namespace fswth {

int CRealtimeTuner::_VisualOffset;

CRealtimeTuner::CRealtimeTuner() : _bActive(false), _bHaveKeyFocus(0), _bDirty(0), _bWait(false) {
    _InputKeyCapture._pKeyEventCallback = HandleKeyEvent;
}

CRealtimeTuner::~CRealtimeTuner() {
    for (auto *pNode = _Variables.first; pNode; pNode = pNode->next)
        delete pNode->info;
}

bool CRealtimeTuner::Setup() {
    _bActive = false;
    _bHaveKeyFocus = 0;
    _bDirty = 1;
    _bWait = true;
    return true;
}

void CRealtimeTuner::Cleanup() {
    _DisplayList.RemoveAll();
    _CurSelection.ptr = nullptr;
}

// Lists what is open; the selection stays on its line
void CRealtimeTuner::Update(float) {
    if (!_bDirty)
        return;
    const CTuneVariableBase *pSelected = _CurSelection.ptr ? _CurSelection.ptr->info : nullptr;
    _DisplayList.RemoveAll();
    for (auto *pNode = _Variables.first; pNode; pNode = pNode->next) {
        _DisplayList.Append(pNode->info);
        pNode->info->GetChildren(_DisplayList);
    }
    _CurSelection = ZeroList<CTuneVariableBase *>::Iterator(_DisplayList);
    while (pSelected && _CurSelection.ptr && _CurSelection.ptr->info != pSelected)
        ++_CurSelection;
    _bDirty = 0;
}

void CRealtimeTuner::Render(ZeroCamera *) {
    if (!_bActive || _bDirty)
        return;
    CUIFont *pFont = CUIFont::GetFont(CRC("CONSOLE"));
    if (!pFont)
        return;
    const ZeroColor unselect(0xffffffff), shadow(0xff000000), select(0xffffd000);
    pFont->Draw("Realtime Tuning", 50, 60, unselect, 2, shadow, -1);
    int y = _VisualOffset + 80;
    for (auto *pNode = _DisplayList.first; pNode; pNode = pNode->next, y += 12) {
        char text[256];
        pNode->info->GetString(text);
        pFont->Draw(text, 50, y, pNode == _CurSelection.ptr ? select : unselect, 2, shadow, -1);
    }
}

CRealtimeTuner &CRealtimeTuner::Get() {
    static CRealtimeTuner manager;
    return manager;
}

// The keys as Windows numbers them: the arrows or the number pad; the separator
// closes, + and - move the list
void CRealtimeTuner::HandleKeyEvent(InputKeyEvent &Event) {
    CRealtimeTuner &tuner = Get();
    if (!(Event._Type & INPUT_KEY_EVENT_UP))
        return;
    auto &selection = tuner._CurSelection;
    switch (Event._VirtualKey) {
    case 0x25:
    case 0x64:
    case 0x27:
    case 0x66:
        if (!tuner._bActive || !selection.ptr)
            break;
        if (Event._VirtualKey == 0x27 || Event._VirtualKey == 0x66)
            ++*selection.ptr->info;
        else
            --*selection.ptr->info;
        tuner._bDirty = selection.ptr->info->HasChildren();
        break;
    case 0x26:
    case 0x68:
        if (tuner._bActive && selection.ptr) {
            --selection;
            if (!selection.ptr)
                selection.End();
        }
        break;
    case 0x28:
    case 0x62:
        if (tuner._bActive && selection.ptr) {
            ++selection;
            if (!selection.ptr)
                selection.Begin();
        }
        break;
    case 0x6b:
        _VisualOffset -= 10;
        break;
    case 0x6d:
        _VisualOffset += 10;
        break;
    case 0x6c:
        if (tuner._bWait)
            tuner._bWait = false;
        else
            tuner.SetActive(false);
        break;
    }
}

void CRealtimeTuner::SetActive(bool bActive) {
    if (_bActive == bActive)
        return;
    _bActive = bActive;
    if (bActive) {
        Input::SetKeyFocus(&_InputKeyCapture);
        return;
    }
    _InputKeyCapture.Unlink();
    _bWait = true;
}

bool CRealtimeTuner::GetActive() const {
    return _bActive;  // inlined
}

CTuneVariableBase::CTuneVariableBase(CTuneVariableBase *pParent, const char *pName) : _pParent(pParent) {
    str::Copy(_Name, pName, sizeof _Name);  // inlined
}

CTuneVariableBase::CTuneVariableBase() : _Name(), _pParent(nullptr) {}

CTuneVariableBase CTuneVariableBase::operator++() {
    return *this;
}

CTuneVariableBase CTuneVariableBase::operator--() {
    return *this;
}

bool CTuneVariableBase::HasChildren() {
    return false;
}

void CTuneVariableBase::GetChildren(ZeroList<CTuneVariableBase *> &outList) {}

void CTuneVariableBase::AddChild(CTuneVariableBase *pChild) {}

void CTuneVariableBase::GetString(char *pioStr) {
    str::Copy(pioStr, _Name, sizeof _Name);
}

void CTuneVariableBase::SetString(const char *pStr) {
    str::Copy(_Name, pStr, sizeof _Name);
}

int CTuneVariableBase::GetIndent() {
    return _pParent ? _pParent->GetIndent() + 10 : 0;
}

// A name that ends in + begins open
CTuningGroup::CTuningGroup(CTuneVariableBase *pParent, const char *pName, const char *pUserData)
    : CTuneVariableBase(pParent, pName), _bOpen(0), _pUserData(pUserData) {
    const int length = str::Len(pName);
    if (length && pName[length - 1] == '+')
        _bOpen = 1;
}

CTuningGroup::~CTuningGroup() {
    for (auto *pNode = _Children.first; pNode; pNode = pNode->next)
        delete pNode->info;
}

CTuneVariableBase CTuningGroup::operator++() {
    _bOpen = 1;
    return *this;
}

CTuneVariableBase CTuningGroup::operator--() {
    _bOpen = 0;
    return *this;
}

void CTuningGroup::GetString(char *pioStr) {
    std::sprintf(pioStr, "%c%s%s%s", _bOpen ? '-' : '+', _Name, _pUserData ? ": " : "", _pUserData ? _pUserData : "");
}

bool CTuningGroup::HasChildren() {
    return _Children.count > 0;
}

void CTuningGroup::GetChildren(ZeroList<CTuneVariableBase *> &outList) {
    if (!_bOpen)
        return;
    for (auto *pNode = _Children.first; pNode; pNode = pNode->next) {
        outList.Append(pNode->info);
        pNode->info->GetChildren(outList);
    }
}

void CTuningGroup::AddChild(CTuneVariableBase *pChild) {
    _Children.Append(pChild);
}

void CRealtimeTuner::Register(CTuneVariableBase *pVariable, CTuneVariableBase *pParent) {
    if (pParent)
        pParent->AddChild(pVariable);
    else
        _Variables.Append(pVariable);
    _bDirty = 1;
}

CTuneVariableBase *CRealtimeTuner::RegisterGroup(const char *pName, CTuneVariableBase *pParent, const char *pUserData) {
    CTuningGroup *pGroup = new CTuningGroup(pParent, pName, pUserData);
    Register(pGroup, pParent);
    return pGroup;
}

}  // namespace fswth
