#include "import/menu.h"

namespace fswth::import {
using namespace fsw::import::xbox;

namespace {
struct Reader {
    Bytes file;
    bool pc = false;
    size_t pos = 0;
    const char* error = nullptr;

    bool fail(const char* what) {
        if (!error) error = what;
        return false;
    }
    Bytes take(size_t n) {
        const Bytes b = Sub(file, pos, n);
        if (b.size() != n) fail("the menu file is cut off");
        else pos += n;
        return b;
    }
    uint8_t u8() { const Bytes b = take(1); return b.empty() ? 0 : b[0]; }
    uint32_t u32() { return U32(take(4), 0); }
    int i32() { return int(u32()); }
    float f32() { return F32(take(4), 0); }
    std::string text() {
        const uint32_t n = u32();
        if (n > 255) return fail("a name in the menu file is too long"), std::string{};  // the game's buffer: 256
        const Bytes b = take(n);
        std::string s(b.begin(), b.end());
        while (!s.empty() && !s.back()) s.pop_back();
        return s;
    }

    bool control(MenuControl& c, int depth) {
        using C = MenuControl;
        switch (c.type) {
        case C::Control: break;
        case C::Menu: c.backMenu = u32(); break;
        case C::Button: c.nextMenu = u32(); break;
        case C::MenuItemList: c.useItemPlacementForScroll = u8() != 0, c.itemsInColumn = i32(); break;
        case C::VariableText: c.dataType = i32(), c.dataKey = u32(); [[fallthrough]];
        case C::StaticText:
            c.font = text(), c.textKey = u32(), c.shadow = i32(), c.overrideAlpha = i32(), c.textFlags = u8();
            c.maxPixelsOnALine = i32();
            if (pc) take(4);
            break;
        case C::Image:
            c.texture = text(), c.fullScreen = u8() != 0, c.useDimensions = u8() != 0, c.tileType = i32();
            break;
        case C::TextEntry:
            c.enterCallback = u32(), c.dataKey = u32(), c.dataLength = i32(), c.columns = i32(), c.currentChar = i32();
            c.texture = text(), c.texture2 = text(), c.font = text();
            break;
        case C::Line:
            for (float& f : c.end) f = f32();
            for (float& f : c.start) f = f32();
            break;
        case C::Rectangle:
            for (float& f : c.end) f = f32();
            break;
        case C::TextEdit:
            c.font = text(), c.dataKey = u32(), c.dataLength = i32(), c.enterCallback = u32(), c.texture = text();
            break;
        default: return fail("unknown control type in the menu file");
        }
        for (float& f : c.matrix) f = f32();
        if (u8() != c.type) return fail("a control's type does not match its record");
        c.typeName = u32(), c.name = u32(), c.width = f32(), c.height = f32(), c.color = u32();
        c.visibleCallback = u32(), c.updateCallback = u32(), c.renderCallback = u32();
        c.flags = u32(), c.visibleFlag = u8();
        const uint32_t children = u32();
        c.horizJustification = u8(), c.vertJustification = u8(), c.childOffset = f32(), c.childXOffset = f32(), c.dataID = u32();
        if (error) return false;
        if (children > (file.size() - pos) / 80 || depth > 32) return fail("impossible child count in the menu file");
        c.children.reserve(children);
        for (uint32_t i = 0; i < children; ++i) {
            auto& child = c.children.emplace_back();
            child.type = MenuControl::Type(u8());
            if (error || !control(child, depth + 1)) return false;
        }
        return true;
    }
};
}  // namespace

bool MenuFile::read(Bytes file, std::string* error) {
    std::string first;
    for (bool form : {false, true}) {
        menus.clear();
        pc = form;
        Reader in{file, form};
        if (in.u32() != 0 || in.u32() != kVersion) in.fail("not a menu file of version 13");
        const uint32_t count = in.u32();
        if (!in.error && count > file.size() / 80) in.fail("impossible menu count");
        for (uint32_t i = 0; i < count && !in.error; ++i) {
            auto& menu = menus.emplace_back();
            menu.type = MenuControl::Menu;
            in.control(menu, 0);
        }
        if (!in.error && in.pos != file.size()) in.fail("bytes left over after the last menu");
        if (!in.error) return true;
        if (!form) first = in.error;
    }
    menus.clear();
    if (error) *error = first;
    return false;
}

namespace {
struct Writer {
    std::vector<uint8_t> out;

    void bytes(const void* p, size_t n) { out.insert(out.end(), static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n); }
    template <typename... T> void put(const T&... v) { (bytes(&v, sizeof v), ...); }
    void text(const std::string& s) {
        put(uint32_t(s.size() + 1));
        bytes(s.c_str(), s.size() + 1);
    }

    void control(const MenuControl& c) {
        using C = MenuControl;
        switch (c.type) {
        case C::Control: break;
        case C::Menu: put(c.backMenu); break;
        case C::Button: put(c.nextMenu); break;
        case C::MenuItemList: put(uint8_t(c.useItemPlacementForScroll), c.itemsInColumn); break;
        case C::VariableText: put(c.dataType, c.dataKey); [[fallthrough]];
        case C::StaticText: text(c.font), put(c.textKey, c.shadow, c.overrideAlpha, c.textFlags, c.maxPixelsOnALine); break;
        case C::Image: text(c.texture), put(uint8_t(c.fullScreen), uint8_t(c.useDimensions), c.tileType); break;
        case C::TextEntry:
            put(c.enterCallback, c.dataKey, c.dataLength, c.columns, c.currentChar);
            text(c.texture), text(c.texture2), text(c.font);
            break;
        case C::Line: put(c.end, c.start); break;
        case C::Rectangle: put(c.end); break;
        case C::TextEdit: text(c.font), put(c.dataKey, c.dataLength, c.enterCallback), text(c.texture); break;
        }
        put(c.matrix, uint8_t(c.type), c.typeName, c.name, c.width, c.height, c.color, c.visibleCallback, c.updateCallback,
            c.renderCallback, c.flags, c.visibleFlag, uint32_t(c.children.size()), c.horizJustification, c.vertJustification,
            c.childOffset, c.childXOffset, c.dataID);
        for (const auto& child : c.children) put(uint8_t(child.type)), control(child);
    }
};
}  // namespace

std::vector<uint8_t> MenuFile::write() const {
    Writer w;
    w.put(uint32_t(0), uint32_t(kVersion), uint32_t(menus.size()));
    for (const auto& m : menus) w.control(m);
    return std::move(w.out);
}

const MenuControl* MenuFile::find(uint32_t nameCrc) const {
    for (const auto& m : menus) if (m.name == nameCrc) return &m;
    return nullptr;
}
}  // namespace fswth::import
