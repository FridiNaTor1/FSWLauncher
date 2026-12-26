#include "fswth/ui/UIMouseCursor.h"

#include <SDL.h>

#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/runtime/unported.h"

namespace fswth {

// This version of the game has no pointer: Pos() is always 0, 0. The port shows the system's (menusystem/MenuKeyboard).
static ZeroPoint<int> g_Pos(0, 0);
static bool g_bVisible;

CUIMouseCursor *CUIMouseCursor::Get() {
    static CUIMouseCursor cursor;
    return &cursor;
}

void CUIMouseCursor::Setup() {
    UNPORTED("CUIMouseCursor::Setup");  // inlined
}

void CUIMouseCursor::Cleanup() {
    UNPORTED("CUIMouseCursor::Cleanup");  // inlined
}

bool CUIMouseCursor::IsValid() {
    UNPORTED_RETURN("CUIMouseCursor::IsValid", bool);  // inlined
}

void CUIMouseCursor::Update(float, int, int) {
    UNPORTED("CUIMouseCursor::Update");  // inlined
}

void CUIMouseCursor::Render() {
    UNPORTED("CUIMouseCursor::Render");  // inlined
}

void CUIMouseCursor::Clear() {
    UNPORTED("CUIMouseCursor::Clear");  // inlined
}

void CUIMouseCursor::Show(bool bShow) {
    if (bShow != g_bVisible)
        OSShow(bShow);
    g_bVisible = bShow;
}

bool CUIMouseCursor::IsVisible() {
    return g_bVisible;
}

void CUIMouseCursor::SetType(TUIMouseCursorType) {
    UNPORTED("CUIMouseCursor::SetType");  // inlined
}

void CUIMouseCursor::OSShow(bool bShow) {
    SDL_ShowCursor(bShow ? SDL_ENABLE : SDL_DISABLE);
}

TUIMouseCursorType CUIMouseCursor::GetType() {
    UNPORTED_RETURN("CUIMouseCursor::GetType", TUIMouseCursorType);  // inlined
}

void CUIMouseCursor::Center() {
    UNPORTED("CUIMouseCursor::Center");  // inlined
}

void CUIMouseCursor::SetSensitivity(int) {
    UNPORTED("CUIMouseCursor::SetSensitivity");  // inlined
}

const ZeroPoint<int> &CUIMouseCursor::VirtualPos() {
    UNPORTED_RETURN("CUIMouseCursor::VirtualPos", const ZeroPoint<int> &);  // inlined
}

void CUIMouseCursor::SetPos(int x, int y) {
    g_Pos = ZeroPoint<int>(x, y);
}

void CUIMouseCursor::SetAllowUpdate(bool) {
    UNPORTED("CUIMouseCursor::SetAllowUpdate");  // inlined
}

int CUIMouseCursor::Scale(int, int) {
    UNPORTED_RETURN("CUIMouseCursor::Scale", int);  // inlined
}

const ZeroPoint<int> &CUIMouseCursor::Pos() {
    return g_Pos;
}

}  // namespace fswth
