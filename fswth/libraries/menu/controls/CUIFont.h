#pragma once
#include <memory>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroArray.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTree.h"

namespace fswth {

namespace import { struct UIFont; }

class CUIFont {
public:
    enum : int {
        FONT_UNDERLINE = 1, FONT_SHADOW, FONT_OUTLINE = 4, FONT_BLUR = 8, FONT_NOSCALE = 16, FONT_LEFT = 0,
        FONT_RIGHT = 32, FONT_CENTER = 64, FONT_TOP = 0, FONT_BOTTOM = 128, FONT_VCENTER = 256, FONT_SINGLE = 512,
        FONT_WRAP = 1024,
    };
    enum TAsian : int {
        ASIAN_NONE, ASIAN_JAPANESE, ASIAN_KOREAN,
    };
    struct Glyph;
    struct FontChar;
    struct FontHeader;
    struct Glyph {
        wchar code;
        ZeroTexGroup *texture;
    };
    struct FontChar {
        unsigned short code;
        unsigned short row : 6;
        unsigned short x : 10;
        unsigned char plane : 2;
        unsigned char width : 6;
    };
    struct FontHeader {
        int count;
        int _nHeight;
        int height1;
        int height1rows;
        int height2;
        int bmpWidth;
        int bmpHeight;
    };
    typedef void UI_BLUR_CallBack(ZeroSurface *, ZeroSurface *, int);
    typedef ZeroTree<CUIFont *,CRC> FontDatabaseType;

    static void InitShaders();
    static void InitFontSys(CUIFont::TAsian asian, bool widescreen, float scale, void (*callback)(ZeroSurface *,
            ZeroSurface *, int));
    static void SetFontScale(float scale);
    static void SetGlyphTable(const CUIFont::Glyph *glyphs, int count);
    static CUIFont *CreateFont(CRC);
    static void CleanupFontSys();
    static CUIFont *GetFont(CRC);
    int GetHeight(bool scale);
    int GetWidth(const char *str, bool scale, int len);
    int GetWidth(const wchar *str, bool scale, int len);
    int GetWidth(wchar code, bool scale);
    bool HasChar(wchar code);
    int GetGlyphWidth(wchar code, bool scale);  // of a button in a text, "{A}"
    void Draw(const char *str, int x, int y, const ZeroColor &color, int flags, const ZeroColor &color2, int len);
    void Draw(const wchar *str, float x, float y, const ZeroColor &color, int flags, const ZeroColor &color2,
            int len);
    void Draw(const wchar *str, int x, int y, const ZeroColor &color, int flags, const ZeroColor &color2, int len);
    void Draw3D(const char *str, const ZeroMatrix &mat, const ZeroColor &color, int flags, const ZeroColor &color2,
            int len);
    void Draw3D(const wchar *str, const ZeroMatrix &mat, const ZeroColor &color, int flags, const ZeroColor &color2,
            int len);
    void WordWrap(const wchar *str, int &offset, int &size, int &width, int maxWidth, bool scale, int len);
    void DrawEx(const char *str, float x, float y, int width, int height, const ZeroColor &color, int flags,
            const ZeroColor &color2, int len);
    void DrawEx(const wchar *str, float x, float y, int width, int height, const ZeroColor &color, int flags,
            const ZeroColor &color2, int len);
    void DrawEx(const wchar *str, int x, int y, int width, int height, const ZeroColor &color, int flags,
            const ZeroColor &color2, int len);
    void CalcArea(const wchar *str, int &width, int &height, int flags, int len);
    CUIFont(const CUIFont &) = default;
    CUIFont();
    CUIFont(CRC);
    ~CUIFont();
    bool IsValid();
    bool Read(CRC);
    void Use(const import::UIFont &font);
    const CUIFont::FontChar *FindChar(wchar code);
    void UpdateMaterial(ZeroRenderDescriptor &desc, const ZeroColor &color, ZeroMaterial *pMaterial);
    void DrawLine(const wchar *str, float x, float y, int width, const ZeroColor &color, int flags,
            const ZeroColor &color2, int len);
    void Blur(ZeroRenderDescriptor &desc);
    const CUIFont::Glyph *FindGlyph(wchar code) const;
    CUIFont &operator=(const CUIFont &) = default;

    // The option "sharp fonts": the material with the letters for this many display pixels to one of the font's; null: the
    // game's own
    static void SetSharp(bool bSharp);
    static bool IsSharp();
    // For the tests: told every text in a box (its size in the box and the box's), and every line on the screen (box 0 x 0)
    typedef void Watcher(const CUIFont &font, const wchar *str, int len, float x, float y, int width, int height, int boxWidth,
            int boxHeight);
    static Watcher *s_pWatcher;
    ZeroMaterial *GetSharpMaterial(float scale);
    // What the letters of a text have in common, and where one lies in the text and in the font's picture
    struct Letters {
        ZeroMaterial *pMaterial;
        bool bScale, bSharp;
        float fHeight, fInside, fInCell, fEdge, fEnd;
    };
    struct Face {
        float left, top, right, bottom;
        short u0, v0, u1, v1;
    };
    Letters GetLetters(int flags);
    Face GetFace(const FontChar &letter, const Letters &letters, float &x) const;
    // On the screen, as a text before it in the same letters was drawn (XBFlatDraws). False: it has to go the long way
    bool DrawFlat(const wchar *str, float x, float y, const ZeroColor &color, int flags, const ZeroColor &color2, int len);
    // All fonts' for the whole display, while a level loads: at a font's first text it takes a tenth of a second on the Vita
    static void MakeSharp();

    CRC _filename;
    CUIFont::FontHeader _header;
    CUIFont::FontChar *_chars;
    ZeroSurface *_pTexture;
    void *_pTextureMem;
    ZeroMaterial *_pMaterial;
    bool _bValid;
    struct Sharp;
    std::shared_ptr<Sharp> _pSharp;
    static ZeroMaterial *_pLineMaterial;
    static ZeroMaterial *_pMaterial2D;
    static ZeroMaterial *_pMaterialGlyph;
    static ZeroTree<CUIFont *,CRC> _fontDatabase;
    static bool s_bWidescreen;
    static CUIFont::TAsian s_AsianFonts;
    static float s_FontScale;
    static void (*s_BlurCallback)(ZeroSurface *, ZeroSurface *, int);
    static ZeroArray<CUIFont::Glyph> s_Glyphs;
};

}  // namespace fswth
