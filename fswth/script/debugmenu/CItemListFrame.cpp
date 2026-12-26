#include "fswth/script/debugmenu/CItemListFrame.h"

#include <cmath>
#include <cstring>

#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/runtime/debug_names.h"
#include "fswth/runtime/strings.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/CMenuSystem.h"

namespace fswth {

static const float BUFFER_REGION = 10.0f;
static ZeroColor FONT_COLOR = ZeroColor(0xffc8c8c8);
static ZeroColor SELECTED_FONT_COLOR = ZeroColor(0xff6464ff);
static ZeroColor VEHICLE_ACTIVE_COLOR = ZeroColor(0xff9632d2);
static ZeroColor VEHICLE_INACTIVE_COLOR = ZeroColor(0xff641496);
static ZeroColor SOLDIER_ACTIVE_COLOR = ZeroColor(0xffd29632);
static ZeroColor SOLDIER_INACTIVE_COLOR = ZeroColor(0xff966414);
static ZeroColor CIVILIAN_ACTIVE_COLOR = ZeroColor(0xff32d296);
static ZeroColor CIVILIAN_INACTIVE_COLOR = ZeroColor(0xff149664);
static ZeroColor DISCONNECTED_PLAYER_COLOR = ZeroColor(0xff646464);
static const CRC CONSOLE_FONT("CONSOLE");

static char *NewText(const char *pText) {
    char *pCopy = new char[static_cast<size_t>(str::Len(pText)) + 1];
    std::strcpy(pCopy, pText);
    return pCopy;
}

static int FontHeight(const CUIFont &font) {
    return static_cast<int>(static_cast<float>(font._header._nHeight) * CUIFont::s_FontScale);
}

bool ItemNodeSort(CItemListNode *const &a, CItemListNode *const &b) {
    return str::Compare(a->GetText(), b->GetText()) > 0;
}

CItemListFrame::CItemListFrame() : _cFontName(CONSOLE_FONT), _iSelectedIndex(0), _iLastTopItem(0) {}

CItemListFrame::~CItemListFrame() {
    _itemList.DeleteAll();
}

void CItemListFrame::RenderHighlight(ZeroCamera *pCamera, float fHeight, float fX, float fY) {
    if (_itemList.count <= 0)
        return;
    const ZeroColor color(200, 200, 255, 80);
    ZeroMatrix mPosition = GetIdentityMatrix();
    mPosition.posit___.x = fX;
    mPosition.posit___.y = fY;
    RenderRectangle(pCamera, mPosition, GetWidth(), fHeight, color, color);
}

void CItemListFrame::Render(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) {
    CFrame::Render(pCamera, mParentMatrix);
    CUIFont *pFont = CUIFont::GetFont(CONSOLE_FONT);
    if (!pCamera || !pFont)
        return;
    ZeroVector2 vPosition = GetFirstItemPosition();
    const int iFirst = GetFirstItemIndex();
    int iEnd = GetMaxItemsVisible() + iFirst;
    if (iEnd > _itemList.count)
        iEnd = _itemList.count;
    const ZeroColor noColor(0, 0, 0, 0);
    for (int i = iFirst; i < iEnd; i++) {
        CItemListNode *pItem = GetItemAtIndex(i);
        ZeroMatrix mPosition = GetIdentityMatrix();
        mPosition.posit___ = ZeroVector4(vPosition.x, vPosition.y, 0.0f, 1.0f);
        mPosition = mPosition * mParentMatrix;
        if (i == _iSelectedIndex) {
            const float fHeight = static_cast<float>(FontHeight(*pFont));
            RenderHighlight(pCamera, fHeight, GetCenter().x, fHeight * 0.5f + mPosition.posit___.y);
        }
        pFont->Draw(pItem->GetText(), static_cast<int>(mPosition.posit___.x), static_cast<int>(mPosition.posit___.y),
                pItem->_color, 0, noColor, -1);
        vPosition.y += static_cast<float>(FontHeight(*pFont));
    }
}

void CItemListFrame::Update(float fElapsedTime) {
    for (auto *pNode = _itemList.first; pNode; pNode = pNode->next)
        pNode->info->Update(fElapsedTime);
}

void CItemListFrame::HandleKeyEvent(InputKeyEvent &Event) {
    if (Event._Type != INPUT_KEY_EVENT_DOWN)
        return;
    switch (Event._VirtualKey) {
    case 0x21:  // page up
        SelectPreviousPage();
        break;
    case 0x22:  // page down
        SelectNextPage();
        break;
    case 0x26:  // up
    case 0x68:  // numpad 8
        SelectPreviousItem();
        break;
    case 0x28:  // down
    case 0x62:  // numpad 2
        SelectNextItem();
        break;
    }
}

bool CItemListFrame::SetSelectedIndex(int iSelectedIndex) {
    bool bValid = true;
    if (iSelectedIndex >= _itemList.count) {
        iSelectedIndex = _itemList.count - 1;
        bValid = false;
    }
    if (iSelectedIndex < 0) {
        iSelectedIndex = 0;
        bValid = false;
    }
    _iSelectedIndex = iSelectedIndex;
    return bValid;
}

bool CItemListFrame::SetSelectedItem(CItemListNode *pSelectedItem) {
    if (!pSelectedItem)
        return false;
    int iIndex = 0;
    for (auto *pNode = _itemList.first; pNode; pNode = pNode->next, iIndex++) {
        if (pSelectedItem->GetText() && pNode->info->GetText() &&
                !str::Compare(pSelectedItem->GetText(), pNode->info->GetText())) {
            SetSelectedIndex(iIndex);
            return true;
        }
    }
    return false;
}

int CItemListFrame::GetSelectedIndex() {
    return _iSelectedIndex;
}

CItemListNode *CItemListFrame::GetSelectedItem() {
    return GetItemAtIndex(_iSelectedIndex);
}

CItemListNode *CItemListFrame::GetItemAtIndex(int iIndex) {
    if (!_itemList.count || iIndex >= _itemList.count)
        return nullptr;
    return _itemList.GetNth(iIndex)->info;
}

void CItemListFrame::AddItem(CPlayer *pPlayer) {
    if (pPlayer)
        AddItem(new CPlayerItemListNode(pPlayer));
}

void CItemListFrame::AddItem(const wchar *pText) {
    char buffer[40];
    str::Copy(buffer, pText, sizeof buffer);
    AddItem(new CTextItemListNode(buffer));
}

void CItemListFrame::AddItem(CItemListNode *pItem) {
    _itemList.InsertSortedFunc(pItem, ItemNodeSort);
}

void CItemListFrame::AddItem(CCore *pCore) {
    AddItem(new CCoreItemListNode(pCore));
}

void CItemListFrame::AddItem(CRC cName) {
    // The way from a CRC back to its name is compiled out of the original: every item is called "DebugOnly" there and
    // the menu, which goes by the texts, leads nowhere.
    AddItem(new CTextItemListNode(debug_names::Text(cName)));
}

void CItemListFrame::RemoveItem(CItemListNode *pNode) {
    for (auto *pItem = _itemList.first; pItem; pItem = pItem->next) {
        if (pItem->info != pNode)
            continue;
        delete pNode;
        _itemList.Remove(pItem);
        SetSelectedIndex(_iSelectedIndex);
        return;
    }
}

void CItemListFrame::ClearItems() {
    _itemList.DeleteAll();
    _iLastTopItem = 0;
    _iSelectedIndex = 0;
}

int CItemListFrame::GetItemCount() {
    return _itemList.count;
}

int CItemListFrame::GetMaxItemsVisible() {
    float fFontHeight = 1.0f;
    if (const CUIFont *pFont = CUIFont::GetFont(CONSOLE_FONT))
        fFontHeight = static_cast<float>(FontHeight(*pFont));
    return static_cast<int>(floor((_vSize.y - BUFFER_REGION * 2.0f) / fFontHeight));
}

ZeroVector2 CItemListFrame::GetFirstItemPosition() {
    const ZeroVector2 vCenter = GetCenter();
    return ZeroVector2(vCenter.x - GetWidth() * 0.5f + BUFFER_REGION, vCenter.y - GetHeight() * 0.5f + BUFFER_REGION);
}

void CItemListFrame::SelectNextItem() {
    SetSelectedIndex(_iSelectedIndex + 1);
}

void CItemListFrame::SelectPreviousItem() {
    SetSelectedIndex(_iSelectedIndex - 1);
}

void CItemListFrame::SelectNextPage() {
    const int iTop = _iLastTopItem - _iSelectedIndex;
    SetSelectedIndex(_iSelectedIndex + GetMaxItemsVisible());
    _iLastTopItem = _iSelectedIndex + iTop;
}

void CItemListFrame::SelectPreviousPage() {
    const int iTop = _iLastTopItem - _iSelectedIndex;
    SetSelectedIndex(_iSelectedIndex - GetMaxItemsVisible());
    _iLastTopItem = _iSelectedIndex + iTop;
}

int CItemListFrame::GetFirstItemIndex() {
    const int iVisible = GetMaxItemsVisible();
    const int iLast = _iLastTopItem - 1 + iVisible;
    if (_iSelectedIndex < _iLastTopItem)
        _iLastTopItem = _iSelectedIndex;
    else if (_iSelectedIndex > iLast)
        _iLastTopItem += _iSelectedIndex - iLast;
    if (_iLastTopItem > _itemList.count - iVisible)
        _iLastTopItem = _itemList.count - iVisible;
    if (_iLastTopItem < 0)
        _iLastTopItem = 0;
    return _iLastTopItem;
}

CItemListNode::CItemListNode() : _color(FONT_COLOR), _selectedColor(SELECTED_FONT_COLOR) {}

CCoreItemListNode::CCoreItemListNode() : _pCore(nullptr) {}

CCoreItemListNode::CCoreItemListNode(CCore *pCore) : _pCore(pCore) {}

CCoreItemListNode::~CCoreItemListNode() {}

const char *CCoreItemListNode::GetText() {
    return debug_names::Text(_pCore);  // the original has one fixed text for all, see AddItem(CRC)
}

void CCoreItemListNode::Update(float fElapsedTime) {
    if (_pCore) {
        const bool bActive = _pCore->_coreState == CCore::CSTATE_ACTIVE;
        if (_pCore->_eType == CCore::CT_CIVILIAN)
            _color = bActive ? CIVILIAN_ACTIVE_COLOR : CIVILIAN_INACTIVE_COLOR;
        else if (_pCore->_eType == CCore::CT_SOLDIER)
            _color = bActive ? SOLDIER_ACTIVE_COLOR : SOLDIER_INACTIVE_COLOR;
        else if (_pCore->_eType == CCore::CT_VEHICLE)
            _color = bActive ? VEHICLE_ACTIVE_COLOR : VEHICLE_INACTIVE_COLOR;
    }
    const auto lighter = [](unsigned char c) { return static_cast<unsigned char>(c + 60 < 256 ? c + 60 : 255); };
    _selectedColor = _color;
    _selectedColor.r = lighter(_color.r);
    _selectedColor.g = lighter(_color.g);
    _selectedColor.b = lighter(_color.b);
}

CTextItemListNode::CTextItemListNode() : _pText(nullptr) {}

CTextItemListNode::CTextItemListNode(const char *pText) : _pText(pText ? NewText(pText) : nullptr) {}

CTextItemListNode::~CTextItemListNode() {
    delete[] _pText;
}

const char *CTextItemListNode::GetText() {
    return _pText;
}

CPlayerItemListNode::CPlayerItemListNode() : _pPlayer(nullptr), _pText(nullptr) {}

CPlayerItemListNode::CPlayerItemListNode(CPlayer *pPlayer) : _pPlayer(pPlayer) {
    char buffer[32];
    str::Copy(buffer, pPlayer->_playerName, sizeof buffer);
    _pText = NewText(buffer);
}

CPlayerItemListNode::~CPlayerItemListNode() {
    delete[] _pText;
}

const char *CPlayerItemListNode::GetText() {
    return _pText;
}

void CPlayerItemListNode::Update(float fElapsedTime) {
    _color = _selectedColor = FONT_COLOR;
    if (!_pPlayer)
        return;
    if (_pPlayer->_bIsSpectator)
        _color = _selectedColor = SOLDIER_ACTIVE_COLOR;
    if (!_pPlayer->_bInGame)
        _color = _selectedColor = DISCONNECTED_PLAYER_COLOR;
}

CPlayer *CPlayerItemListNode::GetPlayer() {
    return _pPlayer;
}

CCore *CCoreItemListNode::GetCore() {
    return _pCore;
}

CPlayer *CItemListNode::GetPlayer() {
    return nullptr;
}

const ZeroColor &CItemListNode::GetColor() {
    return _color;  // inlined
}

const ZeroColor &CItemListNode::GetSelectedColor() {
    return _selectedColor;  // inlined
}

CCore *CItemListNode::GetCore() {
    return nullptr;
}

void CItemListNode::Update(float fElapsedTime) {}

float floor(float _X) {
    return std::floor(_X);
}

CItemListNode::~CItemListNode() {}

}  // namespace fswth
