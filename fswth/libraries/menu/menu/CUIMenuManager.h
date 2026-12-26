#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/menu/menu/CUIPool.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

class CUIMenuManager {
public:
    static CUIMenuManager &Get();
    static void Init();
    static void Cleanup();
    bool LaunchMenu(int menuIndex);
    bool LaunchMenu(CRC);
    void ClearMenuStack();
    void ClearErrorMenuStack();
    void AddMenu(CUIMenu *pMenu);
    void GoBack();
    bool MenuItemHasFocus();
    int GetMenuCount();
    int GetErrorMenuCount();
    void Update(unsigned int dt);
    void Render(ZeroCamera *pCam);
    CUIMenu *GetTopMenu();
    static CUIControl *CreateControl(unsigned char type);
    bool LoadControls(ZeroFile *file);
    void LoadStrings(char *filename);
    CUIMenuManager(const CUIMenuManager &) = default;
    CUIMenuManager();
    ~CUIMenuManager();
    CUIMenuManager &operator=(const CUIMenuManager &) = default;

    CUIPool _pool;
    int _poolsize;
    ZeroList<CUIMenu *> _Menus;
    ZeroList<int> _MenuStack;
    int _currentMenu;
    ZeroList<int> _ErrorMenuStack;
    int _currentErrorMenu;
    bool _isMenuRenderable;
    static local_players::PerShell<CUIMenuManager *> s_pMenuManager;
};

}  // namespace fswth
