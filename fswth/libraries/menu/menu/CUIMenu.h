#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class CUIMenu : public CUIControl {
public:
    CUIMenu();
    virtual ~CUIMenu();
    virtual bool Create();
    virtual bool Create(void *ptr);
    virtual void Load(ZeroFile *file, CUIControl *pParent);
    virtual bool Load();
    void MoveNext();
    void MovePrev();
    void SetBackMenuNameCRC(CRC);
    void SetDirectory(CRC);
    virtual void AddMenuItem(CUIControl *menuItem);
    CRC GetBackMenuName();
    CRC GetDirectory();
    virtual void Update(unsigned int dt) override;
    virtual void Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) override;
    virtual void DuplicateMembers(CUIControl *pControl) override;
    void GoBack();
    int GetSelectedControlIndex();
    CUIMenuItemList *GetMenuItemList();

    CRC _backMenu;
    CRC _directory;
};

}  // namespace fswth
