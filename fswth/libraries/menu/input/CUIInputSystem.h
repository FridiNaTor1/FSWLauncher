#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

struct CUIPoint {
    CUIPoint(int, int);
    CUIPoint();
    bool operator==(const CUIPoint &) const;
    bool operator!=(const CUIPoint &) const;

    unsigned int x;
    unsigned int y;
};

class CUIInputSystem {
public:
    enum TEvents : int {
        eAction, eUp, eDown, eLeft, eRight, eBack, eStart, eDelete, eWhite, eBlack, eYButton, eBButton, eLeftTrigger,
        eRightTrigger, eLeftThumb, eRightThumb, eKeyBoard, eMouseClick, eMouseDoubleClick, eMouseLDown, eMouseMove,
        eRefresh, eCharDown, eErase, eCount,
    };

    static void Init();
    static CUIInputSystem &Get();
    bool QueryAndClearEvent(CUIInputSystem::TEvents type);
    bool QueryEvent(CUIInputSystem::TEvents type, bool clearflag);
    bool QueryAnyEvent();
    void SetEventUsed(CUIInputSystem::TEvents type);
    void SetEvent(CUIInputSystem::TEvents type, unsigned char key);
    void SetEvent(CUIInputSystem::TEvents type, const CUIPoint &pos);
    void SetEvent(CUIInputSystem::TEvents type);
    const CUIPoint &GetMousePos();
    unsigned char GetLastKeyPressed();
    void Update(unsigned int dt);
    void ClearEvents();
    void ClearEventsProcessed();
    unsigned char GetPasscodeByte();
    bool WasEventProcessed(CUIInputSystem::TEvents type);
    wchar GetChar();
    void SetChar(char text);
    void LockForKeys(bool flag);
    CUIInputSystem();
    ~CUIInputSystem();

    bool _bUsed[24];
    bool _bEventProcessed[24];
    wchar _szChar;
    bool _lockForKeys;
    CUIPoint _mousepos;
    unsigned char _keypressed;
    bool _bEvents[24] = {};
    static local_players::PerShell<CUIInputSystem *> s_pInputSystem;
};

}  // namespace fswth
