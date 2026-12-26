#pragma once
// A CUIFont (libraries/source/menu/controls/cuifont.cpp; CUIFont::Read 0x5233d0): "<name>.fnt" in the pak's temp files,
// the "w" fonts for wide screens. A FontHeader, count FontChar records sorted by code, padding to 4 bytes and a
// bmpWidth x bmpHeight P8 image in the Xbox's Morton order whose bytes hold four 2-bit glyph planes (InitFontSys 0x5239b0 makes the palette that
// splits them: plane 0 bits 0-1, 1 bits 2-3, 2 bits 4-5, 3 bits 6-7).
#include <string>
#include <vector>

#include "import/xbox/bytes.h"
#include "render/display_list.h"

namespace fswth::import {
struct UIFont {
    struct Char {
        uint16_t code;
        uint8_t row, plane, width;  // the text row in the image; the plane; the advance in pixels
        uint16_t x;
    };
    // Where Draw3D 0x523c70 takes a character from and puts it: texel rows [y, y + height) of its plane, drawn from
    // `top` under the line's top. Rows below height1rows are height1 high, the others height2 and moved down so that
    // every row ends on the same line.
    struct Cell { int x, y, width, height, top; };

    int height = 0;       // _nHeight, the line height
    int height1 = 0, height1rows = 0, height2 = 0;
    int bmpWidth = 0, bmpHeight = 0;
    std::vector<Char> chars;
    std::vector<uint8_t> bitmap;  // row by row

    bool read(fsw::import::xbox::Bytes file, std::string* error = nullptr);
    // FindChar 0x5227f0: the character's record, else the first one (code 0, the empty box).
    const Char& find(uint16_t code) const;
    Cell cell(const Char& c) const;
    // The four planes one below the other (bmpWidth x 4 bmpHeight), white with the plane's value as alpha (0x80 opaque):
    // a character's texel row in it is cell.y + plane * bmpHeight.
    fsw::render::TextureImage planes() const;
};
}  // namespace fswth::import
