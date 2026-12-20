#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build and sign a WarriorSpy server release (the release workflow's server job; DEPLOY.md, Self-update).

  release.py build VERSION OUTDIR [--commit SHA]   warriorspy-server-VERSION.tar.gz + .sha256 + .sig in OUTDIR,
                                                   signed with the key in WARRIORSPY_SIGNING_KEY (64 hex digits)
                                                   or the file named by WARRIORSPY_SIGNING_KEY_FILE
  release.py keygen KEYFILE                        a new signing key (hex, mode 600); prints its public key for
                                                   release_key.py
  release.py verify TARBALL                        check TARBALL against its .sha256 and .sig next to it with
                                                   release_key.py's keys (as updater.py does)

The archive holds one folder, warriorspy-server-VERSION/, with what install.sh installs (its FILES and STATIC
lists), install.sh, the systemd units, the docs and VERSION (JSON: version, commit). The signature covers
statement(): the archive's name, version and SHA-256, so a valid signature cannot be moved to another version."""
import argparse
import gzip
import hashlib
import io
import json
import os
from pathlib import Path
import re
import sys
import tarfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import ed25519  # noqa: E402
from updater import statement, verify  # noqa: E402
import versions  # noqa: E402

UNITS = ('warriorspy.service', 'warriorspy-health.service', 'warriorspy-health.timer',
         'warriorspy-update.service', 'warriorspy-update.timer')
DOCS = ('install.sh', 'LICENSE', 'README.md', 'DEPLOY.md')


def asset_name(version):
    return f'warriorspy-server-{version}.tar.gz'


def install_lists():
    """install.sh's FILES and STATIC (one place decides what a release holds)."""
    script = (HERE / 'install.sh').read_text()
    lists = {}
    for name in ('FILES', 'STATIC'):
        found = re.search(rf'^{name}="([^"]*)"', script, re.M)
        if not found:
            raise ValueError(f'install.sh has no {name}=')
        lists[name] = found.group(1).split()
    return lists['FILES'], ['static/' + f for f in lists['STATIC']]


def archive(version, commit=''):
    """The release archive's bytes (the same bytes for the same sources: fixed times, owners and order)."""
    files, static = install_lists()
    top = f'warriorspy-server-{version}'
    raw = io.BytesIO()
    with tarfile.open(fileobj=raw, mode='w', format=tarfile.PAX_FORMAT) as tar:
        def add(name, data, mode):
            info = tarfile.TarInfo(f'{top}/{name}')
            info.size, info.mode, info.mtime = len(data), mode, 0
            info.uid = info.gid = 0
            info.uname = info.gname = 'root'
            tar.addfile(info, io.BytesIO(data))
        manifest = {'version': version, 'commit': commit, 'minimum_client': versions.MINIMUM_CLIENT,
                    'protocol': versions.PROTOCOL}
        add('VERSION', (json.dumps(manifest, indent=1) + '\n').encode(), 0o644)
        for name in sorted(set(files) | set(static) | set(UNITS) | set(DOCS)):
            add(name, (HERE / name).read_bytes(), 0o755 if name == 'install.sh' else 0o644)
    packed = io.BytesIO()
    with gzip.GzipFile(fileobj=packed, mode='wb', mtime=0) as gz:
        gz.write(raw.getvalue())
    return packed.getvalue()


def signing_key():
    text = os.environ.get('WARRIORSPY_SIGNING_KEY', '')
    if not text and os.environ.get('WARRIORSPY_SIGNING_KEY_FILE'):
        text = Path(os.environ['WARRIORSPY_SIGNING_KEY_FILE']).read_text()
    text = text.strip()
    if not re.fullmatch(r'[0-9a-fA-F]{64}', text):
        raise SystemExit('Set WARRIORSPY_SIGNING_KEY (64 hex digits) or WARRIORSPY_SIGNING_KEY_FILE.')
    return bytes.fromhex(text)


def build(version, out, commit=''):
    if versions.parse(version) is None or not re.fullmatch(r'[0-9A-Za-z.+-]{1,32}', version):
        raise SystemExit(f'Not a release version: {version!r}')
    secret = signing_key()
    out.mkdir(parents=True, exist_ok=True)
    data = archive(version, commit)
    name = asset_name(version)
    digest = hashlib.sha256(data).hexdigest()
    (out / name).write_bytes(data)
    (out / (name + '.sha256')).write_text(f'{digest}  {name}\n')
    (out / (name + '.sig')).write_text(ed25519.sign(secret, statement(name, version, digest)).hex() + '\n')
    public = ed25519.public_key(secret).hex()
    import release_key
    if public not in release_key.PUBLIC_KEYS:
        print(f'warning: the signing key {public} is not in release_key.py; servers will refuse this release',
              file=sys.stderr)
    print(f'{out / name}\nsha256 {digest}\nsigned by {public}')


def keygen(path):
    secret = os.urandom(32)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, 'w') as file:
        file.write(secret.hex() + '\n')
    print(ed25519.public_key(secret).hex())


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='command', required=True)
    b = sub.add_parser('build')
    b.add_argument('version')
    b.add_argument('out', type=Path)
    b.add_argument('--commit', default='')
    k = sub.add_parser('keygen')
    k.add_argument('keyfile', type=Path)
    v = sub.add_parser('verify')
    v.add_argument('tarball', type=Path)
    args = parser.parse_args()
    if args.command == 'build':
        build(args.version.removeprefix('v'), args.out, args.commit)
    elif args.command == 'keygen':
        keygen(args.keyfile)
    else:
        name = args.tarball.name
        found = re.fullmatch(r'warriorspy-server-(.+)\.tar\.gz', name)
        if not found:
            raise SystemExit('Not a server release archive name')
        data = args.tarball.read_bytes()
        sha = Path(str(args.tarball) + '.sha256').read_text()
        sig = Path(str(args.tarball) + '.sig').read_text()
        problem = verify(name, found.group(1), data, sha, sig)
        print(problem or 'valid: checksum and signature')
        return 1 if problem else 0
    return 0


if __name__ == '__main__':
    sys.exit(main())
