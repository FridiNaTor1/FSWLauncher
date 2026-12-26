#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/debugmenu/CFrame.h"

namespace fswth {

class CItemListNode {
public:
    CItemListNode(const CItemListNode &) = default;
    CItemListNode();
    virtual ~CItemListNode();
    virtual CPlayer *GetPlayer();
    virtual const char *GetText() = 0;
    const ZeroColor &GetColor();
    const ZeroColor &GetSelectedColor();
    virtual CCore *GetCore();
    virtual void Update(float fElapsedTime);
    CItemListNode &operator=(const CItemListNode &) = default;

    ZeroColor _color;
    ZeroColor _selectedColor;
};

class CItemListFrame : public CFrame {
public:
    enum TItemListType : int {
        NORMAL, CORE_LIST,
    };

    CItemListFrame(const CItemListFrame &) = default;
    CItemListFrame();
    virtual ~CItemListFrame();
    virtual void Render(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) override;
    virtual void Update(float fElapsedTime) override;
    virtual void HandleKeyEvent(InputKeyEvent &Event) override;
    bool SetSelectedItem(CItemListNode *pSelectedItem);
    bool SetSelectedIndex(int iSelectedIndex);
    int GetSelectedIndex();
    CItemListNode *GetSelectedItem();
    CItemListNode *GetItemAtIndex(int iIndex);
    void SelectNextItem();
    void SelectPreviousItem();
    void SelectNextPage();
    void SelectPreviousPage();
    void AddItem(CItemListNode *pItem);
    void AddItem(CRC);
    void AddItem(CCore *pCore);
    void AddItem(CPlayer *pPlayer);
    void AddItem(const wchar *pText);
    void RemoveItem(CItemListNode *pNode);
    void ClearItems();
    int GetItemCount();
    int GetMaxItemsVisible();
    ZeroVector2 GetFirstItemPosition();
    int GetFirstItemIndex();
    void RenderHighlight(ZeroCamera *pCamera, float fHeight, float fX, float fY);
    CItemListFrame &operator=(const CItemListFrame &) = default;

    ZeroList<CItemListNode *> _itemList;
    CRC _cFontName;
    int _iSelectedIndex;
    int _iLastTopItem;
};

class CCoreItemListNode : public CItemListNode {
public:
    CCoreItemListNode(const CCoreItemListNode &) = default;
    CCoreItemListNode(CCore *pCore);
    CCoreItemListNode();
    virtual ~CCoreItemListNode();
    virtual const char *GetText() override;
    virtual CCore *GetCore() override;
    virtual void Update(float fElapsedTime) override;
    CCoreItemListNode &operator=(const CCoreItemListNode &) = default;

    CCore *_pCore;
};

class CTextItemListNode : public CItemListNode {
public:
    CTextItemListNode(const CTextItemListNode &) = default;
    CTextItemListNode(const char *pText);
    CTextItemListNode();
    virtual ~CTextItemListNode();
    virtual const char *GetText() override;
    CTextItemListNode &operator=(const CTextItemListNode &) = default;

    char *_pText;
};

class CPlayerItemListNode : public CItemListNode {
public:
    CPlayerItemListNode(const CPlayerItemListNode &) = default;
    CPlayerItemListNode(CPlayer *pPlayer);
    CPlayerItemListNode();
    virtual ~CPlayerItemListNode();
    virtual const char *GetText() override;
    virtual void Update(float fElapsedTime) override;
    virtual CPlayer *GetPlayer() override;
    CPlayerItemListNode &operator=(const CPlayerItemListNode &) = default;

    CPlayer *_pPlayer;
    char *_pText;
};

bool ItemNodeSort(CItemListNode *const &a, CItemListNode *const &b);
float floor(float _X);

}  // namespace fswth
