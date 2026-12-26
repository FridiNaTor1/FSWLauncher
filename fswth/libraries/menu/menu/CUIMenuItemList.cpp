#include "fswth/libraries/menu/menu/CUIMenuItemList.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static ZeroList<CUIControl *>::Iterator FindSelected(ZeroList<CUIControl *> &list) {
    auto it = list.GetHead();
    while (it && !(*it && (*it)->_bSelected))
        ++it;
    return it;
}

// Whether an entry can be seen may depend on what is selected, so it is selected first and given up again if it cannot.
static bool MoveSelection(CUIControl *pFrom, CUIControl *pTo) {
    if (!pTo || !pTo->_bSelectable)
        return false;
    pFrom->SetSelected(false, 0, 0);
    pTo->SetSelected(true, 0, 0);
    if (pTo->Visible(0, true))
        return true;
    pFrom->SetSelected(true, 0, 0);
    pTo->SetSelected(false, 0, 0);
    return false;
}

// Where only grey or hidden entries follow in the column, the original stops. Here the nearest one of another column that
// stands further up or down is taken: from RESUME, over the grey SAVE REPLAY, to QUIT.
static void MoveToOtherColumn(ZeroList<CUIControl *> &list, CUIControl *pFrom, bool bDown) {
    if (AsOriginal())
        return;
    struct Entry {
        CUIControl *pControl;
        float rows, columns;
    };
    std::vector<Entry> entries;
    const ZeroVector3 from = pFrom->GetPosition();
    for (auto it = list.GetHead(); it; ++it)
        if (*it) {
            const ZeroVector3 to = (*it)->GetPosition();
            if (const float rows = bDown ? to.y - from.y : from.y - to.y; rows > 0.5f)
                entries.push_back({*it, rows, std::fabs(to.x - from.x)});
        }
    std::ranges::stable_sort(entries, [](const Entry &a, const Entry &b) { return a.rows != b.rows ? a.rows < b.rows : a.columns < b.columns; });
    for (const Entry &entry : entries)
        if (MoveSelection(pFrom, entry.pControl))
            return;
}

static ZeroVector3 MousePosition() {
    const CUIPoint &mouse = CUIInputSystem::Get().GetMousePos();
    return ZeroVector3(static_cast<float>(mouse.x), static_cast<float>(mouse.y), 0.0f);
}

CUIMenuItemList::CUIMenuItemList() : _bUseItemPlacementforScroll(true), _itemsInColumn(3) {
    _type = 5;
}

CUIMenuItemList::~CUIMenuItemList() {}

void CUIMenuItemList::Load(ZeroFile *file, CUIControl *pParent) {
    file->Read8(&_bUseItemPlacementforScroll, 1, 1);
    file->Read32(&_itemsInColumn, 4, 1);
    CUIControl::Load(file, pParent);
    if (_ControlList.first && _ControlList.first->info)
        _ControlList.first->info->SetSelected(true, 0, 0);
}

int CUIMenuItemList::GetSelectedItemIndex() {
    int index = 0;
    for (auto it = _ControlList.GetHead(); it; ++it, index++)
        if (*it && (*it)->_bSelected)
            return index;
    return -1;
}

void CUIMenuItemList::SetSelectedItem(int index) {
    int i = 0;
    for (auto it = _ControlList.GetHead(); it; ++it, i++)
        if (*it)
            (*it)->SetSelected(i == index, 0, 0);
}

void CUIMenuItemList::SetSelectedItem(CRC nameCRC) {
    for (auto it = _ControlList.GetHead(); it; ++it)
        if (*it)
            (*it)->SetSelected((*it)->_nameCRC == nameCRC, 0, 0);
}

void CUIMenuItemList::SetFirstVisibleSelected() {
    bool found = false;
    for (auto it = _ControlList.GetHead(); it; ++it) {
        if (!*it)
            continue;
        const bool select = !found && (*it)->Visible(0, true) && (*it)->_bSelectable;
        (*it)->SetSelected(select, 0, 0);
        found |= select;
    }
}

int CUIMenuItemList::GetFirstVisibleIndex() {
    int index = 0;
    for (auto it = _ControlList.GetHead(); it; ++it, index++)
        if (*it && (*it)->Visible(0, true))
            return index;
    return -1;
}

// The number of entries if there is none.
int CUIMenuItemList::GetIndexFromID(uint32_t dataID) {
    int index = 0;
    for (auto it = _ControlList.GetHead(); it; ++it, index++)
        if (*it && static_cast<uint32_t>((*it)->_dataID) == dataID)
            break;
    return index;
}

void CUIMenuItemList::DuplicateMembers(CUIControl *pControl) {
    CUIControl::DuplicateMembers(pControl);
}

void CUIMenuItemList::MoveOnPos(int x, int y, bool bCheckDragSelect) {
    CUIControl *pSelected = nullptr;
    for (auto it = _ControlList.GetHead(); it; ++it)
        if (*it && (*it)->_bSelected)
            pSelected = *it;
    for (auto it = _ControlList.GetHead(); it; ++it) {
        CUIControl *pControl = *it;
        if (!pControl || (bCheckDragSelect && !pControl->_bDragSelect))
            return;
        if (!pControl->Visible(0, true) || !pControl->_bSelectable)
            continue;
        if (!pControl->GetSelectedControl(ZeroVector3(static_cast<float>(x), static_cast<float>(y), 0.0f)))
            continue;
        if (pSelected)
            pSelected->SetSelected(false, 0, 0);
        pControl->SetSelected(true, 0, 0);
        return;
    }
}

void CUIMenuItemList::MoveUp() {
    auto it = FindSelected(_ControlList);
    if (!it)
        return;
    CUIControl *pControl = *it;
    int index = pControl->GetIndex();
    if (_bUseItemPlacementforScroll && _itemsInColumn != 0)
        index %= _itemsInColumn;
    const bool bColumn = index > 0 && _bUseItemPlacementforScroll;
    for (; index > 0 && it; index--) {
        --it;
        if (it && MoveSelection(pControl, *it))
            return;
    }
    if (bColumn)
        MoveToOtherColumn(_ControlList, pControl, false);
}

void CUIMenuItemList::MoveDown() {
    auto it = FindSelected(_ControlList);
    if (!it)
        return;
    CUIControl *pControl = *it;
    int index = pControl->GetIndex();
    int last = _ControlList.count - 1;
    if (_bUseItemPlacementforScroll && _itemsInColumn != 0) {
        index %= _itemsInColumn;
        last = _itemsInColumn - 1;
    }
    bool bPassed = false;
    for (; index < last && it; index++) {
        ++it;
        if (it && MoveSelection(pControl, *it))
            return;
        bPassed |= static_cast<bool>(it);
    }
    if (bPassed && _bUseItemPlacementforScroll)
        MoveToOtherColumn(_ControlList, pControl, true);
}

void CUIMenuItemList::MoveLeft() {
    auto it = FindSelected(_ControlList);
    if (!it)
        return;
    CUIControl *pControl = *it;
    if (!_bUseItemPlacementforScroll) {
        MoveDown();
        return;
    }
    if (pControl->GetIndex() - _itemsInColumn < 0)
        return;
    for (int i = 0; i < _itemsInColumn && it; i++)
        --it;
    if (it)
        MoveSelection(pControl, *it);
}

void CUIMenuItemList::MoveRight() {
    auto it = FindSelected(_ControlList);
    if (!it)
        return;
    CUIControl *pControl = *it;
    if (!_bUseItemPlacementforScroll) {
        MoveUp();
        return;
    }
    if (pControl->GetIndex() + _itemsInColumn >= _ControlList.count)
        return;
    for (int i = 0; i < _itemsInColumn && it; i++)
        ++it;
    if (it)
        MoveSelection(pControl, *it);
}

void CUIMenuItemList::Update(unsigned int dt) {
    CUIControl::Update(dt);
    CUIInputSystem &input = CUIInputSystem::Get();
    if (AnyVisibleControl()) {
        if (input.QueryAndClearEvent(CUIInputSystem::eDown))
            MoveDown();
        if (input.QueryAndClearEvent(CUIInputSystem::eUp))
            MoveUp();
        if (_bUseItemPlacementforScroll) {
            if (input.QueryAndClearEvent(CUIInputSystem::eLeft))
                MoveLeft();
            if (input.QueryAndClearEvent(CUIInputSystem::eRight))
                MoveRight();
        }
    }
    if (input.QueryAndClearEvent(CUIInputSystem::eMouseMove))
        MoveOnPos(static_cast<int>(input._mousepos.x), static_cast<int>(input._mousepos.y), true);
}

bool CUIMenuItemList::AnyVisibleControl() {
    for (auto it = _ControlList.GetHead(); it; ++it)
        if (*it && (*it)->Visible(0, true) && (*it)->_bSelectable)
            return true;
    return false;
}

bool CUIMenuItemList::AnyControlHasFocus() {
    for (auto it = _ControlList.GetHead(); it; ++it)
        if (*it && (*it)->_bSelected && (*it)->GetSelectedControl(MousePosition()))
            return true;
    return false;
}

void CUIMenuItemList::SetItemPlacementForScroll(bool flag) {
    _bUseItemPlacementforScroll = flag;
}

bool CUIMenuItemList::GetItemPlacementForScrollFlag() {
    return _bUseItemPlacementforScroll;
}

void CUIMenuItemList::SetItemsInColumn(int itemcount) {
    _itemsInColumn = itemcount;
}

int CUIMenuItemList::GetItemsInColumn() {
    return _itemsInColumn;
}

bool CUIMenuItemList::Create() {
    UNPORTED_RETURN("CUIMenuItemList::Create", bool);  // no menu is made this way
}

bool CUIMenuItemList::Create(void *ptr) {
    UNPORTED_RETURN("CUIMenuItemList::Create", bool);  // no menu is made this way
}

bool CUIMenuItemList::Load() {
    return true;
}

}  // namespace fswth
