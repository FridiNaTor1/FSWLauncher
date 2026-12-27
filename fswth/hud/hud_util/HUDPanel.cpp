#include "fswth/hud/hud_util/HUDPanel.h"

#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

bool HUDPanel::Setup(HUDPanelType Type, CRC TextureCRC) {
    if (_pTexGroup)
        Clear();
    _pTexGroup = HUDUtil::CreateTexGroup(TextureCRC);
    if (!_pTexGroup)
        return false;
    _Type = Type;
    return true;
}

void HUDPanel::Cleanup() {
    Clear();
}

void HUDPanel::Clear() {
    _Mat = GetIdentityMatrix();
    _ListNode.Unlink();
    _ListNode.SetObject(this);
    _Color = ZeroColor(0xff, 0xff, 0xff, 0xff);
    _OccludedColor = ZeroColor(0, 0, 0, 0x60);
    _Type = HUD_PANEL_TYPE_NONE;
    _pTexGroup = nullptr;
    _bAim = false;
}

HUDPanel::HUDPanel() {
    Clear();
}

void HUDPanel::Setup(HUDPanelType Type) {
    if (_pTexGroup)
        Clear();
    _Type = Type;
}

bool HUDPanel::IsValid() const {
    return _pTexGroup != nullptr;
}

HUDPanelType HUDPanel::GetType() const {
    return _Type;  // inlined
}

void HUDPanel::SetTexGroup(ZeroTexGroup *value) {
    _pTexGroup = value;  // inlined
}

ZeroTexGroup *HUDPanel::GetTexGroup() const {
    return _pTexGroup;  // inlined
}

}  // namespace fswth
