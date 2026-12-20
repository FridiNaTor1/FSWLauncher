#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-update checks (updater.py, release.py, install.sh) against a fake release feed: a local HTTP server with a
GitHub-style release list and the release archives, in a private user + network namespace (root there, loopback
only) with a stand-in systemctl that runs server.py, as install-dryrun.sh. Used by ctest (warriorspy_update).

  updatetest.py [--keep DIR]

Checks: Ed25519 against the RFC 8032 vectors and OpenSSL; a newer release installs (health checked, database
backed up, the newest version published for the game notice); a bad checksum and a bad signature are refused;
with players online the restart is announced (the server's NEWS carries the countdown), held while a mission runs
(up to the grace time) and then done; a release failing its health check is rolled back and not tried again;
self_update=0 installs nothing; a release archive with a path outside its folder is refused."""
import configparser
import hashlib
import http.server
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
failures = []


def check(ok, what):
    print(('ok   ' if ok else 'FAIL ') + what, flush=True)
    if not ok:
        failures.append(what)


def loopback_up():
    """`ip link set lo up` without ip: SIOCGIFFLAGS / SIOCSIFFLAGS with IFF_UP."""
    import fcntl
    import socket
    import struct
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        request = struct.pack('16sH14x', b'lo', 0)
        flags = struct.unpack('16sH14x', fcntl.ioctl(sock, 0x8913, request))[1]
        fcntl.ioctl(sock, 0x8914, struct.pack('16sH14x', b'lo', flags | 1))


def namespaced():
    """Re-run inside `unshare -rn` (root in a user namespace, own loopback); 77 when that is unavailable."""
    if os.environ.get('WARRIORSPY_UPDATETEST_NS') == '1':
        loopback_up()
        return None
    if not shutil.which('unshare'):
        print('skipped: needs unshare')
        return 77
    env = dict(os.environ, WARRIORSPY_UPDATETEST_NS='1')
    # In a Flatpak development sandbox (no namespaces inside) the host's unshare and python3 run it.
    for prefix, python in ([], sys.executable), (['flatpak-spawn', '--host', '--env=WARRIORSPY_UPDATETEST_NS=1'], 'python3'):
        if prefix and not shutil.which(prefix[0]):
            continue
        if subprocess.run(prefix + ['unshare', '-rn', 'true'], capture_output=True).returncode == 0:
            return subprocess.run(prefix + ['unshare', '-rn', python, '-B', __file__, *sys.argv[1:]],
                                  env=env).returncode
    print('skipped: no user namespaces')
    return 77


def ed25519_checks(work):
    import ed25519
    secret = bytes.fromhex('9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60')
    public = ed25519.public_key(secret)
    signature = ed25519.sign(secret, b'')
    check(public.hex() == 'd75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a' and signature.hex() ==
          'e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25b'
          'f5f0595bbe24655141438e7a100b', 'Ed25519: RFC 8032 test 1')
    secret2 = bytes.fromhex('c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7')
    message = bytes.fromhex('af82')
    check(ed25519.sign(secret2, message).hex() ==
          '6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed'
          '28dc027beceea1ec40a', 'Ed25519: RFC 8032 test 3')
    check(ed25519.verify(public, b'', signature) and not ed25519.verify(public, b'x', signature) and
          not ed25519.verify(public, b'', signature[:63] + bytes([signature[63] ^ 1])), 'Ed25519: verify')
    if shutil.which('openssl'):
        # OpenSSL signs with a key we made; ed25519.py must accept it, and OpenSSL ours.
        der = bytes.fromhex('302e020100300506032b657004220420') + secret2
        (work / 'k.der').write_bytes(der)
        (work / 'm').write_bytes(b'release statement')
        made = subprocess.run(['openssl', 'pkeyutl', '-sign', '-rawin', '-keyform', 'DER', '-inkey', str(work / 'k.der'),
                               '-in', str(work / 'm'), '-out', str(work / 's')], capture_output=True)
        if made.returncode == 0:
            check(ed25519.verify(ed25519.public_key(secret2), b'release statement', (work / 's').read_bytes()),
                  'Ed25519: an OpenSSL signature verifies')
            (work / 's').write_bytes(ed25519.sign(secret2, b'release statement'))
            ok = subprocess.run(['openssl', 'pkeyutl', '-verify', '-rawin', '-keyform', 'DER', '-inkey',
                                 str(work / 'k.der'), '-in', str(work / 'm'), '-sigfile', str(work / 's')],
                                capture_output=True).returncode == 0
            check(ok, 'Ed25519: OpenSSL verifies our signature')


class Feed:
    """The fake GitHub: /releases (the list) and /assets/<file>."""

    def __init__(self, folder):
        self.folder, self.releases = folder, []
        feed = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def do_GET(self):
                if self.path.startswith('/releases'):
                    body = json.dumps(feed.releases).encode()
                else:
                    path = feed.folder / Path(self.path).name
                    if not self.path.startswith('/assets/') or not path.is_file():
                        self.send_error(404)
                        return
                    body = path.read_bytes()
                self.send_response(200)
                self.send_header('Content-Length', str(len(body)))
                self.end_headers()
                self.wfile.write(body)

        self.server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        self.url = f'http://127.0.0.1:{self.server.server_address[1]}'
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def publish(self, tag, names=(), draft=False):
        assets = [{'name': n, 'browser_download_url': f'{self.url}/assets/{n}'} for n in names]
        self.releases.insert(0, {'tag_name': tag, 'draft': draft, 'prerelease': False, 'assets': assets})


def build(source, version, out, key_hex, env=None):
    subprocess.run([sys.executable, '-B', str(source / 'release.py'), 'build', version, str(out), '--commit', 'test'],
                   check=True, capture_output=True, env=dict(os.environ, WARRIORSPY_SIGNING_KEY=key_hex, **(env or {})))
    name = f'warriorspy-server-{version}.tar.gz'
    return [name, name + '.sha256', name + '.sig']


def main(keep):
    work = Path(keep) if keep else Path(tempfile.mkdtemp(prefix='wsupdate-'))
    work.mkdir(parents=True, exist_ok=True)
    try:
        return run(work)
    finally:
        stop = work / 'pid'
        if stop.exists():
            subprocess.run(['kill', stop.read_text().strip()], capture_output=True)
        if not keep:
            shutil.rmtree(work, ignore_errors=True)


def run(work):
    import ed25519
    import release_key
    import updater
    import client
    ed25519_checks(work)

    key = os.urandom(32)
    other = os.urandom(32)
    release_key.PUBLIC_KEYS = (ed25519.public_key(key).hex(),)
    assets = work / 'assets'
    assets.mkdir()
    feed = Feed(assets)

    # The stand-in systemctl: restart runs the current release's server.py.
    systemctl = work / 'systemctl'
    systemctl.write_text(f'''#!/bin/sh
case "$1" in
restart)
  [ -f "{work}/pid" ] && kill $(cat "{work}/pid") 2>/dev/null && sleep 0.5
  mkdir -p "{work}/data" "{work}/logs"
  (cd "{work}/data" && exec python3 -B "{work}/opt/current/server.py" "{work}/etc/server.ini" >/dev/null 2>>"{work}/server.err") &
  echo $! > "{work}/pid" ;;
esac
exit 0
''')
    systemctl.chmod(0o755)
    os.environ.update(WARRIORSPY_PREFIX=str(work / 'opt'), WARRIORSPY_CONFIG=str(work / 'etc/server.ini'),
                      WARRIORSPY_UNITS=str(work / 'units'), WARRIORSPY_DATA=str(work / 'data'),
                      WARRIORSPY_LOGS=str(work / 'logs'), SYSTEMCTL=str(systemctl))
    for d in ('units', 'data', 'logs'):
        (work / d).mkdir(exist_ok=True)

    # The first install: release 0.1.0 by hand (its archive's install.sh).
    first = work / 'first'
    build(HERE, '0.1.0', first, key.hex())
    import tarfile
    with tarfile.open(first / 'warriorspy-server-0.1.0.tar.gz') as tar:
        tar.extractall(first, filter='data')
    installed = subprocess.run(['sh', str(first / 'warriorspy-server-0.1.0' / 'install.sh')], capture_output=True,
                               text=True)
    check(installed.returncode == 0, f'release 0.1.0 installs by hand ({installed.stderr.strip()[-200:]})')
    check(updater.installed_version(work / 'opt') == (0, 1, 0, 0), 'the installed release knows its version')
    cfg_text = (work / 'etc/server.ini').read_text()
    check('[update]' in cfg_text and 'restart_file=' in cfg_text, 'install.sh adds [update] to the config')
    check((work / 'units/warriorspy-update.timer').exists(), 'install.sh installs the update timer')

    config = configparser.ConfigParser(interpolation=None)
    config.read(work / 'etc/server.ini')
    status = work / 'fake-status.json'
    config['update'].update(feed=feed.url + '/releases', state_dir=str(work / 'state'), prefix=str(work / 'opt'),
                            interval='0', restart_minutes='0.05', grace_minutes='0.05')

    def players(**counts):
        status.write_text(json.dumps(dict({'time': time.time(), 'signed_in': 0, 'online': 0, 'rooms': 0,
                                           'relays': 0, 'missions': 0}, **counts)))

    def updater_run(**options):
        updater_config = configparser.ConfigParser(interpolation=None)
        updater_config.read_dict(config)
        updater_config['update'].update(options)
        return updater.run(updater_config, **{k: v for k, v in hooks.items() if v})

    hooks = {'sleep': None}
    # Nobody online (the real status file, written by the running server).
    time.sleep(1)
    real_status = json.loads(Path(config['update']['status_file']).read_text())
    check(real_status.get('online') == 0 and 'missions' in real_status, f'the server writes its status file')
    config['update']['status_file'] = str(status)
    players()

    # 1. A newer release: installed, healthy, backed up, the newest version published.
    feed.publish('v0.2.0', build(HERE, '0.2.0', assets, key.hex()))
    code = updater_run()
    check(code == 0 and updater.installed_version(work / 'opt') == (0, 2, 0, 0), 'newer release 0.2.0 installed')
    latest = json.loads(Path(config['update']['latest_file']).read_text())
    check(latest.get('latest') == '0.2.0', 'the newest release is published for the game notice')
    check(len(list((work / 'state/backups').glob('accounts-*.sqlite3'))) == 1, 'database backed up before the update')
    health = subprocess.run([sys.executable, '-B', str(work / 'opt/current/healthcheck.py'), '--quiet', '127.0.0.1'])
    check(health.returncode == 0, 'the updated server answers its health check')

    # 2. Bad checksum.
    names = build(HERE, '0.3.0', assets, key.hex())
    good_sha = (assets / names[1]).read_text()
    (assets / names[1]).write_text('0' * 64 + '  ' + names[0] + '\n')
    feed.publish('v0.3.0', names)
    check(updater_run() == 1 and updater.installed_version(work / 'opt') == (0, 2, 0, 0),
          'a bad checksum is refused (0.2.0 keeps running)')
    state = json.loads((work / 'state/state.json').read_text())
    check(state['refused']['0.3.0']['why'] == 'checksum mismatch', 'the refusal says why')

    # 3. Bad signature (signed with a key the server does not know).
    (assets / names[1]).write_text(good_sha)
    build(HERE, '0.3.0', work / 'other', other.hex())
    shutil.copy(work / 'other' / names[2], assets / names[2])
    check(updater_run() == 1 and updater.installed_version(work / 'opt') == (0, 2, 0, 0),
          'a bad signature is refused')
    # The signature binds the version: 0.2.0's signature does not pass for 0.3.0.
    shutil.copy(assets / 'warriorspy-server-0.2.0.tar.gz.sig', assets / names[2])
    check(updater_run() == 1, 'a signature of another release is refused')
    build(HERE, '0.3.0', assets, key.hex())

    # 4. Players online: the restart is announced; the server's NEWS carries the countdown; a running mission
    #    holds the restart until the grace time ends; then it is installed and the announcement is gone.
    players(signed_in=2, online=2, missions=1, relays=1)
    seen = {}

    def sleep(seconds):
        if 'news' not in seen:
            seen['file'] = Path(config['update']['restart_file']).exists()
            channel = client.Channel('127.0.0.1')
            try:
                seen['news'] = channel.request(client.OP_NEWS, b'fswps2pal', b'0.3.0')
            finally:
                channel.close()
            old = client.Channel('127.0.0.1')
            try:
                seen["old"] = old.request_raw(client.OP_NEWS, b"fswps2pal")
            finally:
                old.close()
        seen.setdefault('slept', 0)
        seen['slept'] += seconds
        time.sleep(seconds)

    hooks['sleep'] = sleep
    started = time.time()
    code = updater_run()
    took = time.time() - started
    hooks['sleep'] = None
    check(seen.get('file') is True, 'the restart is announced in the restart file')
    news = seen.get('news')
    check(news is not None and news[0] == 0 and news[1] and news[1][0].isdigit() and 0 < int(news[1][0]) <= 3,
          f'NEWS from a current game carries the seconds to the restart ({news})')
    check(seen.get('old') is not None and seen['old'][0] == 0 and not seen['old'][1:].startswith(b'\x01'),
          'an old game gets its plain ticker (ignores the restart)')
    check(code == 0 and took >= 5.5, f'the restart waited for the countdown and the mission grace ({took:.1f} s)')
    check(updater.installed_version(work / 'opt') == (0, 3, 0, 0), 'then 0.3.0 was installed')
    check(not Path(config['update']['restart_file']).exists(), 'the announcement is removed afterwards')

    # 5. A release that fails its health check: rolled back, not tried again.
    broken = work / 'broken-src'
    shutil.copytree(HERE, broken, ignore=shutil.ignore_patterns('__pycache__'))
    with open(broken / 'server.py', 'a') as file:
        file.write('\nsyntax error here\n')
    players()
    feed.publish('v0.4.0', build(broken, '0.4.0', assets, key.hex()))
    code = updater_run()
    check(code == 1 and updater.installed_version(work / 'opt') == (0, 3, 0, 0), 'a failing release is rolled back')
    health = subprocess.run([sys.executable, '-B', str(work / 'opt/current/healthcheck.py'), '--quiet', '127.0.0.1'])
    check(health.returncode == 0, 'the previous release answers again after the rollback')
    check(updater_run() == 0 and updater.installed_version(work / 'opt') == (0, 3, 0, 0),
          'the failed release is not tried again')

    # 6. self_update=0: the feed is read (notice), nothing installed.
    feed.publish('v0.5.0', build(HERE, '0.5.0', assets, key.hex()))
    check(updater_run(self_update='0') == 0 and updater.installed_version(work / 'opt') == (0, 3, 0, 0),
          'self_update=0 installs nothing')
    check(json.loads(Path(config['update']['latest_file']).read_text()).get('latest') == '0.5.0',
          'self_update=0 still publishes the newest version')

    # 7. Drafts are ignored; an archive with a path outside its folder is refused.
    feed.publish('v0.9.0', build(HERE, '0.9.0', work / 'draft', key.hex()), draft=True)
    import io
    import tarfile as tf
    evil = io.BytesIO()
    with tf.open(fileobj=evil, mode='w:gz') as tar:
        info = tf.TarInfo('../escape')
        info.size = 2
        tar.addfile(info, io.BytesIO(b'hi'))
    data = evil.getvalue()
    name = 'warriorspy-server-0.6.0.tar.gz'
    (assets / name).write_bytes(data)
    digest = hashlib.sha256(data).hexdigest()
    (assets / (name + '.sha256')).write_text(f'{digest}  {name}\n')
    (assets / (name + '.sig')).write_text(ed25519.sign(key, updater.statement(name, '0.6.0', digest)).hex())
    feed.publish('v0.6.0', [name, name + '.sha256', name + '.sig'])
    check(updater_run() == 1 and updater.installed_version(work / 'opt') == (0, 3, 0, 0) and
          not (work / 'escape').exists() and not (work / 'state' / 'escape').exists(),
          'an archive with a path outside its folder is refused (and the draft 0.9.0 ignored)')
    log = (work / 'logs/server.log').read_text()
    check('game versions: minimum' in log, 'the server logs its version check at start')
    print('FAILED: ' + '; '.join(failures) if failures else 'all update checks passed')
    return 1 if failures else 0


if __name__ == '__main__':
    code = namespaced()
    if code is None:
        keep = sys.argv[sys.argv.index('--keep') + 1] if '--keep' in sys.argv else ''
        code = main(keep)
    sys.exit(code)
