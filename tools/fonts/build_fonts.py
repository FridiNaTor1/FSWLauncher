#!/usr/bin/env python3
"""Builds the port's bundled outline fonts (fsw/data/fonts/, main/sharp_fonts.h) from their upstream files.

The game's own fonts are 256-slot bitmaps; the port redraws them sharp at the output's scale from outline fonts and
draws Japanese / Korean from CJK outline fonts. The repository holds the cut-down files, so a build needs no
fontTools; run this when the text tables gain characters (the font_coverage test in fsw/tests says so).

  python3 -m venv build/venv && build/venv/bin/pip install fonttools
  build/venv/bin/python tools/fonts/build_fonts.py --src <folder> [--pc <FSW PC folder>] [--text <file>...] [--fresh]

--src: the upstream files (all four, unmodified):
  OCRA.ttf                       OCR-A by John Sauter, public domain, https://sourceforge.net/projects/ocr-a-font/
                                 (OCR-A/1.0), copied as is
  NotoSans-Medium.ttf            Noto Sans Medium (OFL 1.1), https://github.com/notofonts/latin-greek-cyrillic
                                 (fonts/NotoSans/hinted/ttf/NotoSans-Medium.ttf), cut to Windows-1252 and Cyrillic
  NotoSansMonoCJKjp-Regular.otf  Noto Sans Mono CJK JP / KR Regular (OFL 1.1),
  NotoSansMonoCJKkr-Regular.otf  https://github.com/notofonts/noto-cjk (Sans/Mono/), cut to the characters below
The CJK files keep every character of: the port's text tables (fsw/data/text/*-JPN.txt, *-KOR.txt), the PC's
Japanese / Korean tables (--pc: Language/Text_Japanese.lng, Text_Korean.lng), any --text file (UTF-8), and the
committed subset (so a run without the PC folder never drops a character; --fresh starts from nothing).
"""
import argparse, glob, os, shutil, struct, sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
OUT = os.path.join(ROOT, 'fsw', 'data', 'fonts')
CJK = {'JPN': ('NotoSansMonoCJKjp-Regular.otf', 'NotoSansMonoCJKjp-FSW.otf', 'Text_Japanese.lng'),
       'KOR': ('NotoSansMonoCJKkr-Regular.otf', 'NotoSansMonoCJKkr-FSW.otf', 'Text_Korean.lng')}


def read_lng(path):
    """The text of a .lng table (u32 count, 8 reserved bytes, count x (crc, offset), UTF-16LE strings)."""
    d = open(path, 'rb').read()
    if len(d) < 12:
        return ''
    n = struct.unpack_from('<I', d)[0]
    base, text = 12 + 8 * n, []
    for i in range(n):
        _, off = struct.unpack_from('<II', d, 12 + 8 * i)
        p = e = base + off
        while e + 1 < len(d) and d[e:e + 2] != b'\0\0':
            e += 2
        text.append(d[p:e].decode('utf-16-le', 'replace'))
    return '\n'.join(text)


def find(folder, name):
    for root, _, files in os.walk(folder):
        for f in files:
            if f.lower() == name.lower():
                return os.path.join(root, f)
    return None


def subset(src, dst, codepoints):
    from fontTools import subset as fs
    from fontTools.ttLib import TTFont
    options = fs.Options()
    options.hinting = False          # stb_truetype draws unhinted
    options.layout_features = []     # one glyph per character: no shaping
    options.name_IDs = ['*']         # the copyright and licence records stay with the file
    options.notdef_outline = True
    font = TTFont(src)
    s = fs.Subsetter(options)
    s.populate(unicodes=sorted(codepoints))
    s.subset(font)
    font.save(dst)
    return len(font.getBestCmap())


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--src', required=True)
    ap.add_argument('--pc')
    ap.add_argument('--text', nargs='*', default=[])
    ap.add_argument('--fresh', action='store_true')
    ap.add_argument('--out', default=OUT)
    a = ap.parse_args()
    from fontTools.ttLib import TTFont
    os.makedirs(a.out, exist_ok=True)

    shutil.copyfile(os.path.join(a.src, 'OCRA.ttf'), os.path.join(a.out, 'OCRA.ttf'))
    # Console (a Lucida Sans face): the slots are Windows-1252, plus the parts sharp_fonts.cpp builds accented
    # letters from when a face lacks one (dotless i, the spacing accents)
    cp1252 = {ord(bytes([b]).decode('cp1252')) for b in range(0x20, 0x100) if b != 0x7f and
              b not in (0x81, 0x8d, 0x8f, 0x90, 0x9d)} | {0x131, 0x2c6, 0x2ca, 0x2cb, 0x2da, 0x2dc}
    cp1252.update(range(0x400, 0x500))  # Russian, including Ё and ё
    n = subset(os.path.join(a.src, 'NotoSans-Medium.ttf'), os.path.join(a.out, 'NotoSans-Console.ttf'), cp1252)
    print(f'NotoSans-Console.ttf: {n} characters')

    extra = ''.join(open(t, encoding='utf-8').read() for t in a.text)
    for code, (src, dst, lng) in CJK.items():
        chars = set()
        for t in glob.glob(os.path.join(ROOT, 'fsw', 'data', 'text', f'*-{code}.txt')):
            chars |= set(open(t, encoding='utf-8').read())
        if a.pc:
            path = find(a.pc, lng)
            if not path:
                sys.exit(f'{lng} not found under {a.pc}')
            chars |= set(read_lng(path))
        chars |= set(extra)
        target = os.path.join(a.out, dst)
        if not a.fresh and os.path.exists(target):
            chars |= {chr(c) for c in TTFont(target).getBestCmap()}
        # the slots draw U+0000..U+00FF; the cache answers everything past them
        wide = {ord(c) for c in chars if ord(c) > 0xff and not 0xd800 <= ord(c) < 0xe000}
        cmap = TTFont(os.path.join(a.src, src)).getBestCmap()
        missing = sorted(c for c in wide if c not in cmap)
        n = subset(os.path.join(a.src, src), target, {c for c in wide if c in cmap})
        print(f'{dst}: {n} characters' + (f', not in the font: {"".join(map(chr, missing))}' if missing else ''))


if __name__ == '__main__':
    main()
