#!/usr/bin/env python3
"""Builds the port's own menu text tables (fsw/data/text/game-<CODE>.txt) from the releases' text tables.

The menus are the same on every install, so their text is the port's (owner's decision 2026-12-15): every
"menu.*" / "code.*" string of the PC, PS2 and Xbox tables, per language, the PC's wording first (it has seven
languages), then the PS2 discs' (PAL; Japan and Korea for their languages), then Xbox's (Europe, Asia); GameSpy and the translations' Xbox Live become WarriorSpy. Console wording is replaced by
fsw/data/text/port-<CODE>.txt (hand written, loaded over these), which also holds the port's own captions.

  menu_text.py --pc <PC folder> --ps2 <PS2 install>... --xbox <Xbox folder>... --names <names.txt> [--lang JPN KOR]
               [--out <dir>]

--names: one string name per line (the names the executables, the shell CSVs and the port use; the tables only
store CRCs); game-ENG.txt itself will do. Output lines: <name> TAB <text>, the text with \\n \\r \\t \\\\ escaped, sorted by name.
"""
import argparse, os, re, struct

LANGS = {'ENG': 'English', 'FRE': 'French', 'GER': 'German', 'SPA': 'Spanish', 'ITA': 'Italian',
         'JPN': 'Japanese', 'KOR': 'Korean'}

PS2_STEM = {'JPN': 'JAP'}  # the disc's 8.3 name where it is not the language code


def crc(name):
    c = 0xffffffff
    for b in name.lower().encode('latin-1'):
        c ^= b << 24
        for _ in range(8):
            c = ((c << 1) ^ 0x04C11DB7) & 0xffffffff if c & 0x80000000 else (c << 1) & 0xffffffff
    return ~c & 0xffffffff


def read_lng(path):
    out = {}
    if not path or not os.path.exists(path):
        return out
    d = open(path, 'rb').read()
    if len(d) < 12:
        return out
    n = struct.unpack_from('<I', d)[0]
    base = 12 + 8 * n
    for i in range(n):
        k, off = struct.unpack_from('<II', d, 12 + 8 * i)
        p = e = base + off
        while e + 1 < len(d) and d[e:e + 2] != b'\0\0':
            e += 2
        out[k] = d[p:e].decode('utf-16-le', 'replace')
    return out


def find(folder, *names):
    for root, _, files in os.walk(folder):
        for f in files:
            if f.lower() in [n.lower() for n in names]:
                return os.path.join(root, f)
    return None


def brand(text):
    text = re.sub(r'(?i)fsw(用の| )gamespy', 'WarriorSpy', text)
    text = re.sub(r'(?i)gamespy', 'WarriorSpy', text)
    # The PC's translations kept the Xbox's service name where the PC's English says WarriorSpy / online.
    return re.sub(r'(?i)xbox\s*live', 'WarriorSpy', text)


def ps2_glyphs(text):
    # PAL's font slots: '£' is its no-break space, '¼' its registered sign.
    return text.replace('\u00a3', ' ').replace('\u00bc', '\u00ae')


def escape(text):
    return text.replace('\\', '\\\\').replace('\r', '\\r').replace('\n', '\\n').replace('\t', '\\t')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--pc', nargs='+', default=[])
    ap.add_argument('--ps2', nargs='+', default=[])
    ap.add_argument('--xbox', nargs='+', default=[])
    ap.add_argument('--lang', nargs='+', choices=LANGS, default=list(LANGS))
    ap.add_argument('--names', required=True)
    ap.add_argument('--out', default=os.path.join(os.path.dirname(__file__), '..', '..', 'fsw', 'data', 'text'))
    a = ap.parse_args()
    names = {}
    for n in open(a.names, encoding='latin-1').read().split('\n'):
        n = n.split('\t')[0].strip()
        if re.match(r'(?i)(menu|code)\.', n):
            names.setdefault(crc(n), n)
    os.makedirs(a.out, exist_ok=True)
    for code in a.lang:
        full = LANGS[code]
        sources = [read_lng(find(d, f'Text_{full}.lng')) for d in a.pc]
        sources += [{k: ps2_glyphs(v) for k, v in read_lng(find(d, f'TEXT_{PS2_STEM.get(code, code)}.LNG')).items()}
                    for d in a.ps2]
        sources += [read_lng(find(d, f'Text_{full}.lng')) for d in a.xbox]
        rows = {}
        for key, name in names.items():
            for table in sources:
                if key in table:
                    rows[name] = brand(table[key])
                    break
        with open(os.path.join(a.out, f'game-{code}.txt'), 'w', encoding='utf-8', newline='\n') as f:
            f.write(f'# {full} menu text from the PC, PS2 and Xbox releases (tools/text/menu_text.py).\n')
            for name in sorted(rows, key=str.lower):
                f.write(f'{name}\t{escape(rows[name])}\n')
        print(code, len(rows))


if __name__ == '__main__':
    main()
