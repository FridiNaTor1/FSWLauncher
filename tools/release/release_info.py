#!/usr/bin/env python3
"""The release's version and text (RELEASING.md), for the release workflow and for checking a release before tagging.

  tools/release/release_info.py version                 the CMake project version (CMakeLists.txt, the one place)
  tools/release/release_info.py check-tag v0.2.0        fails unless the tag is v<project version> and CHANGELOG.md
                                                        has a section for it
  tools/release/release_info.py notes [--version V] [--commit C] [--date D] [--changes-only]
                                                        the GitHub release text: CHANGELOG.md's section for the
                                                        version, then the downloads table; --changes-only: the section
                                                        alone (FSWLauncher-update.json's notes, the launcher's
                                                        "what's new")

CHANGELOG.md: one "## <version>" heading per release (anything after the version on that line, e.g. a date, is
ignored), newest first; the section runs to the next "## " heading.
"""
import argparse
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]

DOWNLOADS = """
## Downloads

| For | File |
|---|---|
| Linux and Steam Deck (make it executable and run it) | `FSWLauncher-Linux-x86_64.AppImage` |
| Windows (unzip anywhere and open `fsw-launcher.exe`) | `FSWLauncher-Windows-x64-Portable.zip` |
| macOS 15+ (Apple Silicon, extract and move the app to Applications) | `FSWLauncher-macOS-arm64.zip` |
| PlayStation Vita, Full Spectrum Warrior (install with VitaShell; prepare the game data in the launcher) | `FSWPORT01.vpk` |
| PlayStation Vita, Ten Hammers (the same way) | `FSWPORT02.vpk` |
| Android | `FSWLauncher-Android.apk` |
| Meta Quest 3 and 3S, Full Spectrum Warrior in VR (sideload it) | `FSWLauncher-Quest.apk` |

The launchers update themselves (Settings > Updates). The Vita and Quest packages are updated by downloading them
again from this page. SHA-256 checksums are in `SHA256SUMS` and in a `.sha256` file beside each
package. The packages contain no game data: the launcher installs the game from your own copy.
"""


def project_version():
    text = (ROOT / 'CMakeLists.txt').read_text()
    m = re.search(r'^project\(FSWLauncher VERSION (\d+\.\d+\.\d+)', text, re.M)
    if not m:
        raise SystemExit('release_info: no project version in CMakeLists.txt')
    return m.group(1)


def changelog_section(version):
    path = ROOT / 'CHANGELOG.md'
    if not path.is_file():
        return None
    lines = path.read_text(encoding='utf-8').splitlines()
    out, inside = [], False
    for line in lines:
        if line.startswith('## '):
            if inside:
                break
            head = line[3:].strip().lstrip('[v').split()
            inside = bool(head) and head[0].rstrip(']') == version
            continue
        if inside:
            out.append(line)
    if not inside and not out:
        return None
    text = '\n'.join(out).strip()
    return text or None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='command', required=True)
    sub.add_parser('version')
    tag = sub.add_parser('check-tag')
    tag.add_argument('tag')
    notes = sub.add_parser('notes')
    notes.add_argument('--version')
    notes.add_argument('--commit', default='')
    notes.add_argument('--date', default='')
    notes.add_argument('--changes-only', action='store_true')
    a = ap.parse_args()
    version = project_version()
    if a.command == 'version':
        print(version)
        return
    if a.command == 'check-tag':
        if a.tag != 'v' + version:
            raise SystemExit(f'release_info: the tag {a.tag} is not v{version} (CMakeLists.txt project version); '
                             'change the version there first')
        if not changelog_section(version):
            raise SystemExit(f'release_info: CHANGELOG.md has no "## {version}" section with text')
        print(f'v{version}: tag, project version and CHANGELOG.md agree')
        return
    v = a.version or version
    section = changelog_section(v)
    if not section:
        raise SystemExit(f'release_info: CHANGELOG.md has no "## {v}" section with text')
    if a.changes_only:
        sys.stdout.write(section + '\n')
        return
    built = ''
    if a.date or a.commit:
        built = 'Built' + (f' {a.date[:10]}' if a.date else '') + (f' from {a.commit}' if a.commit else '') + '.\n\n'
    sys.stdout.write(built + section + '\n' + DOWNLOADS)


if __name__ == '__main__':
    main()
