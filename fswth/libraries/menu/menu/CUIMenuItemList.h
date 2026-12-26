#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/menu/controls/CUIControl.h"

namespace fswth {

class CUIMenuItemList : public CUIControl {
public:
    CUIMenuItemList();
    virtual ~CUIMenuItemList();
    virtual bool Create();
    virtual bool Create(void *ptr);
    virtual void Load(ZeroFile *file, CUIControl *pParent);
    virtual bool Load();
    virtual int GetSelectedItemIndex();
    void SetSelectedItem(CRC);
    void SetSelectedItem(int index);
    void SetFirstVisibleSelected();
    int GetFirstVisibleIndex();
    int GetIndexFromID(uint32_t dataID);
    virtual void DuplicateMembers(CUIControl *pControl) override;
    void MoveOnPos(int x, int y, bool bCheckDragSelect);
    void MoveUp();
    void MoveDown();
    void MoveLeft();
    void MoveRight();
    virtual void Update(unsigned int dt) override;
    bool AnyVisibleControl();
    bool AnyControlHasFocus();
    void SetItemPlacementForScroll(bool flag);
    bool GetItemPlacementForScrollFlag();
    void SetItemsInColumn(int itemcount);
    int GetItemsInColumn();

    bool _bUseItemPlacementforScroll;
    int _itemsInColumn;
};

}  // namespace fswth
