#pragma once
// "menu.ui", the menu pages of a pak (CUIMenuManager::LoadControls 0x51f490, libraries/source/menu): u32 0, u32 13
// (the version), u32 menu count, then the menus. Every control writes its own fields first, then the CUIControl part
// (CUIControl::Load 0x521e10), whose children follow as {u8 TControlType, control}. This is the page as data; the
// menu code (th's libraries/source/menu) makes its controls from it. The PC's file has one number more in every text.
#include <array>
#include <string>
#include <vector>

#include "import/xbox/bytes.h"

namespace fswth::import {
struct MenuControl {
    enum Type : uint8_t {  // CUIMenuManager::CreateControl 0x51f7a0
        Control = 0, StaticText = 1, Image = 2, Menu = 3, MenuItemList = 5, VariableText = 6, Button = 7, TextEntry = 8,
        Line = 9, Rectangle = 10, TextEdit = 12
    };
    Type type = Control;

    // CUIControl
    std::array<float, 16> matrix{};           // _mat, rows as ZeroMatrix keeps them: the position is [12], [13]
    uint32_t typeName = 0, name = 0;          // CRCs
    float width = 0, height = 0;              // pages are 640 x 480
    uint32_t color = 0;                       // B, G, R, A bytes (ZeroColor)
    uint32_t visibleCallback = 0, updateCallback = 0, renderCallback = 0;  // CRCs of the names the game registers; kNone = none
    uint32_t flags = 0;                       // _bReadOnly.. (field 0xe4)
    uint8_t visibleFlag = 0;
    uint8_t horizJustification = 0, vertJustification = 0;
    float childOffset = 0, childXOffset = 0;
    uint32_t dataID = 0;
    std::vector<MenuControl> children;

    uint32_t backMenu = 0;                    // Menu: the page B goes to
    uint32_t nextMenu = 0;                    // Button
    bool useItemPlacementForScroll = false;   // MenuItemList
    int itemsInColumn = 0;

    std::string font;                         // StaticText, VariableText, TextEntry, TextEdit
    uint32_t textKey = 0;                     // StaticText: the UI text's key CRC
    int shadow = 0, overrideAlpha = 0, maxPixelsOnALine = 0;
    uint8_t textFlags = 0;                    // 1 underline, 2 wrap, 4 never underline, 8 keep float
    int dataType = 0;                         // VariableText: TVariableType
    uint32_t dataKey = 0;                     // VariableText, TextEntry, TextEdit: the registered variable
    int dataLength = 0, columns = 0, currentChar = 0;
    uint32_t enterCallback = 0;               // TextEntry, TextEdit

    std::string texture;                      // Image; TextEntry: the selected item; TextEdit: the cursor
    std::string texture2;                     // TextEntry: the items not selected
    bool fullScreen = false, useDimensions = false;
    int tileType = 0;                         // TTileType: 0 none, 1 u, 2 v, 3 both

    std::array<float, 3> start{}, end{};      // Line; Rectangle: `end` is the bottom right corner

    static constexpr uint32_t kNone = 0xc9ef9119;  // CalcLowerCRC(""): what an empty name is written as
};

struct MenuFile {
    static constexpr uint32_t kVersion = 13;
    std::vector<MenuControl> menus;
    bool pc = false;  // it was the PC's file
    bool read(fsw::import::xbox::Bytes file, std::string* error = nullptr);
    std::vector<uint8_t> write() const;  // the file as the Xbox has it
    const MenuControl* find(uint32_t nameCrc) const;
};
}  // namespace fswth::import
