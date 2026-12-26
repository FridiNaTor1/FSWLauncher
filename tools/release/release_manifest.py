#!/usr/bin/env python3
"""SHA256SUMS, <file>.sha256 and FSWLauncher-update.json for a folder of release packages (RELEASING.md).

  tools/release/release_manifest.py DIR --version 0.2.0 [--commit HASH] [--date 2026-12-20T12:00:00Z]
                                    [--notes-file FILE] [--require KEY]...

FSWLauncher-update.json is what the launcher's update check reads (launcher/core/update.h): the version, commit and
UTC build date, the release's "what's new" text (--notes-file: CHANGELOG.md's section, release_info.py changes),
every package's file name, size and SHA-256, and which package updates which kind of installation
(the desktop packages and the Android APK update themselves, the Vita VPKs are listed
as plain downloads). The asset names stay the same in every release, so .../releases/latest/download/<name> always
works (the launcher's Vita page downloads FSWPORT01.vpk and FSWPORT01.vpk.sha256 that way). Other files in DIR (the
WarriorSpy server package and its signature) are covered by SHA256SUMS too.
"""
import argparse
import datetime
import hashlib
import json
import pathlib
import re
import sys

# package key -> asset name (tools/release/package_linux.py, tools/windows/package.py --release, cmake/vita.cmake,
# android/build.py)
PACKAGES = {
    'linux-appimage': 'FSWLauncher-Linux-x86_64.AppImage',
    'macos-arm64': 'FSWLauncher-macOS-arm64.zip',
    'windows-portable': 'FSWLauncher-Windows-x64-Portable.zip',
    'vita-vpk': 'FSWPORT01.vpk',
    'vita-th-vpk': 'FSWPORT02.vpk',
    'android-apk': 'FSWLauncher-Android.apk',
    'quest-apk': 'FSWLauncher-Quest.apk',
}
# installation kind (launcher/core/update.h kindKey) -> package key
UPDATER = {
    'linux-appimage': 'linux-appimage',
    'windows-portable': 'windows-portable',
    'macos-arm64': 'macos-arm64',
    'android-package': 'android-apk',
}
MANIFEST = 'FSWLauncher-update.json'
SUMS = 'SHA256SUMS'


def sha256(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as handle:
        for block in iter(lambda: handle.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def build(folder, version, commit, date, require=(), notes=''):
    if not re.fullmatch(r'\d+\.\d+\.\d+', version):
        raise SystemExit(f'release_manifest: version must be x.y.z, got {version!r}')
    if not re.fullmatch(r'\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z', date):
        raise SystemExit(f'release_manifest: date must be YYYY-MM-DDTHH:MM:SSZ, got {date!r}')
    folder = pathlib.Path(folder)
    packages = {}
    for key, name in PACKAGES.items():
        file = folder / name
        if file.is_file():
            packages[key] = {'file': name, 'size': file.stat().st_size, 'sha256': sha256(file)}
    missing = [key for key in require if key not in packages]
    if missing:
        raise SystemExit('release_manifest: missing packages: ' + ', '.join(missing))
    if not packages:
        raise SystemExit(f'release_manifest: no packages in {folder}')
    manifest = {
        'format': 1,
        'version': version,
        'tag': 'v' + version,
        'commit': commit,
        'date': date,
        'notes': notes,
        'packages': packages,
        'updater': {kind: key for kind, key in UPDATER.items() if key in packages},
    }
    (folder / MANIFEST).write_text(json.dumps(manifest, indent=2) + '\n')
    # one .sha256 per package (the format sha256sum -c reads; the launcher's VPK download fetches FSWPORT01.vpk.sha256)
    for p in packages.values():
        (folder / (p['file'] + '.sha256')).write_text(f"{p['sha256']}  {p['file']}\n")
    names = sorted(f.name for f in folder.iterdir() if f.is_file() and f.name != SUMS and not f.name.endswith('.sha256'))
    lines = [f'{sha256(folder / n)}  {n}\n' for n in names]
    (folder / SUMS).write_text(''.join(lines))
    return manifest, lines


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('dir', type=pathlib.Path)
    parser.add_argument('--version', required=True)
    parser.add_argument('--commit', default='')
    parser.add_argument('--date', default=datetime.datetime.now(datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ'))
    parser.add_argument('--notes-file', type=pathlib.Path)
    parser.add_argument('--require', action='append', default=[], help='package key that must be present (repeatable)')
    args = parser.parse_args()
    notes = args.notes_file.read_text(encoding='utf-8').strip() if args.notes_file else ''
    _, lines = build(args.dir, args.version, args.commit, args.date, args.require, notes)
    sys.stdout.write(''.join(lines))


if __name__ == '__main__':
    main()
