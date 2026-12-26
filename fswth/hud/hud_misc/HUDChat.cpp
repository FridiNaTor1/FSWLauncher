#include "fswth/hud/hud_misc/HUDChat.h"

#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/runtime/unported.h"

namespace fswth {

HUDChat g_HUDChat;

HUDChat::HUDChat() {
    UNPORTED("HUDChat::HUDChat");  // inlined
}

void HUDChat::Setup() {
    UNPORTED("HUDChat::Setup");  // inlined
}

void HUDChat::Cleanup() {
    UNPORTED("HUDChat::Cleanup");  // inlined
}

void HUDChat::Update(float) {
    UNPORTED("HUDChat::Update");  // inlined
}

void HUDChat::Submit(ZeroCamera *) {
    UNPORTED("HUDChat::Submit");  // inlined
}

void HUDChat::SetVisible(bool) {
    UNPORTED("HUDChat::SetVisible");  // inlined
}

bool HUDChat::GetVisible() const {
    UNPORTED_RETURN("HUDChat::GetVisible", bool);  // inlined
}

void HUDChat::AddMessage(const char *, ZeroColor) {
    UNPORTED("HUDChat::AddMessage");  // inlined
}

void HUDChat::AddIncomingMessage(const char *) {
    UNPORTED("HUDChat::AddIncomingMessage");  // inlined
}

void HUDChat::ActivateEdit(bool) {
    UNPORTED("HUDChat::ActivateEdit");  // inlined
}

bool HUDChat::IsEditActive() {
    UNPORTED_RETURN("HUDChat::IsEditActive", bool);  // inlined
}

void HUDChat::HandleKeyEvent(InputKeyEvent &) {
    UNPORTED("HUDChat::HandleKeyEvent");  // inlined
}

}  // namespace fswth
