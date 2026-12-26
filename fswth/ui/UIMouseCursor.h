#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroArea.h"

namespace fswth {

enum TUIMouseCursorType : int {
    UI_MOUSE_CURSOR_NONE, UI_MOUSE_CURSOR_ARROW, UI_MOUSE_CURSOR_HOURGLASS, UI_MOUSE_CURSOR_SCROLL_UP,
    UI_MOUSE_CURSOR_SCROLL_RIGHT, UI_MOUSE_CURSOR_SCROLL_DOWN, UI_MOUSE_CURSOR_SCROLL_LEFT, UI_MOUSE_CURSOR_COUNT,
};

class CUIMouseCursor {
public:
    static CUIMouseCursor *Get();
    void Setup();
    void Cleanup();
    bool IsValid();
    void Update(float, int, int);
    void Render();
    void Clear();
    void Show(bool);
    bool IsVisible();
    void SetType(TUIMouseCursorType);
    void OSShow(bool);
    TUIMouseCursorType GetType();
    void Center();
    void SetSensitivity(int);
    const ZeroPoint<int> &VirtualPos();
    void SetPos(int, int);
    const ZeroPoint<int> &Pos();
    void SetAllowUpdate(bool);
    int Scale(int, int);
};

}  // namespace fswth
