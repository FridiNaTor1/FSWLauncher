#!/usr/bin/env python3
"""Builds the launcher's Japanese / Korean fonts (launcher/assets/fonts/NotoSansMonoCJK{jp,kr}-Launcher.otf).

The launcher draws its Japanese and Korean text (launcher/ui/l10n_cjk.inc, the language names in
launcher/core/settings.h) with Noto Sans Mono CJK JP / KR Regular (SIL Open Font License 1.1,
https://github.com/notofonts/noto-cjk, Sans/Mono/), cut to exactly those characters. Run it when the launcher's
Japanese or Korean text gains characters (launcher_tests says so).

  python3 -m venv build/venv && build/venv/bin/pip install fonttools
  build/venv/bin/python tools/fonts/build_launcher_fonts.py --src <folder with NotoSansMonoCJK{jp,kr}-Regular.otf>
"""
import argparse, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_fonts import ROOT, subset  # noqa: E402

OUT = os.path.join(ROOT, 'launcher', 'assets', 'fonts')
FONTS = {'ja': ('NotoSansMonoCJKjp-Regular.otf', 'NotoSansMonoCJKjp-Launcher.otf'),
         'ko': ('NotoSansMonoCJKkr-Regular.otf', 'NotoSansMonoCJKkr-Launcher.otf')}


def literals(line):
    """The C string literals of one line, unescaped."""
    out = []
    for m in re.finditer(r'"((?:[^"\\]|\\.)*)"', line):
        out.append(re.sub(r'\\(.)', lambda e: {'n': '\n'}.get(e.group(1), e.group(1)), m.group(1)))
    return out


def text():
    """The Japanese and Korean text: the table's columns (a row may span three lines) and the language names."""
    src = open(os.path.join(ROOT, 'launcher', 'ui', 'l10n_cjk.inc'), encoding='utf-8').read()
    strings = [s for line in src.splitlines() if not line.lstrip().startswith('//') for s in literals(line)]
    ja = ''.join(strings[1::3]) + '日本語'
    ko = ''.join(strings[2::3]) + '한국어'
    return {'ja': ja, 'ko': ko}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--src', required=True)
    ap.add_argument('--out', default=OUT)
    a = ap.parse_args()
    for lang, chars in text().items():
        src, dst = FONTS[lang]
        # the launcher's Latin faces draw everything below U+3000 (theme.cpp merges only the CJK blocks)
        wide = {ord(c) for c in chars if ord(c) >= 0x3000}
        n = subset(os.path.join(a.src, src), os.path.join(a.out, dst), wide)
        print(f'{dst}: {n} characters')


if __name__ == '__main__':
    main()
