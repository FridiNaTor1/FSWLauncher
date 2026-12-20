#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Cross-save on a local WarriorSpy server: the schema 3 -> 4 migration, the
server checks (info, upload, download, delete, a wrong password, a size or
checksum that does not match, the per-account size cap, the rate limit,
compressed storage) and two game devices (fsw/tests/cross_save_client.cpp),
each with its own HOME and save folder: device A uploads a profile, device B
(with its own profile of the same name) downloads it; B's files must equal A's
and B's old profile must be in its Backup folder. Used by ctest
(warriorspy_cross_save).

  crosssave.py <cross_save_client binary> [--keep DIR] [--measure DIR]

--keep copies device B's save folder to DIR afterwards (to start the game on it).
--measure DIR packs every profile of the save folder DIR (no server) and prints
the bundle and compressed sizes (the per-account cloud size in DEPLOY.md)."""
import hashlib
import os
import secrets
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / 'saves'))
from configure import configure  # noqa: E402
import accounts  # noqa: E402
import client  # noqa: E402
import ports  # noqa: E402
import saves_fixture  # noqa: E402

GAME = b'fswps2pal'
CAP = 400000  # this test's cloud_bytes
failures = []


def check(ok, what):
    print(('ok   ' if ok else 'FAIL ') + what, flush=True)
    if not ok:
        failures.append(what)


def device(binary, work, name):
    home = work / ('home-' + name)
    for sub in ('config', 'data', 'cache', 'state', 'run'):
        (home / sub).mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(home / 'config'), XDG_DATA_HOME=str(home / 'data'),
               XDG_CACHE_HOME=str(home / 'cache'), XDG_STATE_HOME=str(home / 'state'),
               XDG_RUNTIME_DIR=str(home / 'run'), SDL_AUDIODRIVER='dummy')
    saves = home / 'saves'

    def run(ip, nick, password, *command):
        out = subprocess.run([binary, ip, '--known', str(home / 'known'), '--saves', str(saves), nick, password,
                              *command], env=env, capture_output=True, text=True, timeout=60)
        line = out.stdout.strip().splitlines()[-1] if out.stdout.strip() else ''
        print(f'  {name}: {" ".join(command)} -> {line} (exit {out.returncode})', flush=True)
        return line.split(), out.returncode
    return saves, run


def files(folder):
    return {p.name: p.read_bytes() for p in folder.iterdir() if p.is_file()}


class Cloud:
    """The cross-save requests on the account channel, as fsw/network/account.cpp sends them."""

    def __init__(self, ip, nick, password):
        self.ip, self.nick, self.password = ip, nick.encode(), password.encode()

    def simple(self, op):
        channel = client.Channel(self.ip)
        try:
            return channel.request(op, GAME, self.nick, self.password)
        finally:
            channel.close()

    def upload(self, data, sha=None, size=None, profile=b'ALPHA', chunks=None):
        channel = Records(self.ip)
        try:
            fields = (GAME, self.nick, self.password, str(len(data) if size is None else size).encode(),
                      sha or hashlib.sha256(data).digest(), b'Linux', b'test', profile, b'1765000000')
            status, _ = channel.request(client.OP_CLOUD_UPLOAD, *fields)
            if status != accounts.OK:
                return status, []
            for at in range(0, len(data), chunks or 60000):
                channel.send(data[at:at + (chunks or 60000)])
            return channel.reply()
        finally:
            channel.close()

    def download(self):
        channel = Records(self.ip)
        try:
            status, values = channel.request(client.OP_CLOUD_DOWNLOAD, GAME, self.nick, self.password)
            if status != accounts.OK:
                return status, None
            size, data = int(values[0]), b''
            while len(data) < size:
                data += channel.record()
            return status, (values, data)
        finally:
            channel.close()


class Records(client.Channel):
    """A Channel that keeps counting records past the first request / reply (the cross-save transfers)."""

    def __init__(self, ip):
        super().__init__(ip)
        self.sent, self.received = 0, 1

    def request(self, op, *values):
        body = bytes([op]) + b''.join(bytes([len(v)]) + v for v in values)
        self.send(body)
        return self.reply()

    def send(self, plain):
        self.send_raw(client.seal.seal(self.outbound, client.nonce(self.sent), plain))
        self.sent += 1

    def record(self):
        size = int.from_bytes(client.read_exactly(self.sock, 2), 'big')
        plain = client.seal.open_sealed(self.inbound, client.nonce(self.received), client.read_exactly(self.sock, size))
        self.received += 1
        if plain is None:
            raise ValueError('bad record')
        return plain

    def reply(self):
        try:
            plain = self.record()
        except (ConnectionError, OSError):
            return None, []
        values, at = [], 1
        while at < len(plain):
            values.append(plain[at + 1:at + 1 + plain[at]])
            at += 1 + plain[at]
        return plain[0], values


def migration(work):
    path = Path(work) / 'schema3.sqlite3'
    store = accounts.Accounts(str(path), cost=10)
    store.create(GAME.decode(), 'oldie', *store.verifier(b'pw-oldie'))
    with store.db:
        store.db.execute('DROP TABLE cloud')
        store.db.execute('PRAGMA user_version = 3')
    store.db.close()
    store = accounts.Accounts(str(path), cost=10)
    names = {row[0] for row in store.db.execute("SELECT name FROM sqlite_master WHERE type='table'")}
    version = store.db.execute('PRAGMA user_version').fetchone()[0]
    check(version == accounts.SCHEMA >= 4 and 'cloud' in names and store.count() == 1,
          'schema 3 database migrated to the current schema (accounts kept, cloud table added)')
    store.db.close()


def server_checks(ip, work):
    for nick in ('alpha', 'bravo', 'spammer'):
        status, _ = client.call(ip, client.OP_CREATE, GAME, nick, nick + '-pw')
        assert status == accounts.OK, status
    a = Cloud(ip, 'alpha', 'alpha-pw')
    status, values = a.simple(client.OP_CLOUD_INFO)
    check(status == accounts.OK and values == [b'0'], 'info: an empty slot')
    check(a.simple(client.OP_CLOUD_DOWNLOAD)[0] == accounts.EMPTY, 'download: EMPTY without a slot')
    check(Cloud(ip, 'alpha', 'wrong-pw').simple(client.OP_CLOUD_INFO)[0] == accounts.DENIED, 'a wrong password: DENIED')
    data = secrets.token_bytes(1000) + bytes(150000)  # compresses to about 1 KB
    status, values = a.upload(data)
    check(status == accounts.OK and int(values[0]) == len(data) and values[1] == hashlib.sha256(data).digest() and
          values[5] == b'ALPHA', 'upload: OK with the slot fields')
    status, values = a.simple(client.OP_CLOUD_INFO)
    check(status == accounts.OK and values[0] == b'1' and int(values[1]) == len(data) and values[4] == b'Linux',
          'info: size, platform of the slot')
    status, got = a.download()
    check(status == accounts.OK and got[1] == data, 'download: the same bytes')
    db = sqlite3.connect(work / 'accounts.sqlite3')
    stored = db.execute('SELECT length(data), size, data FROM cloud').fetchone()
    check(stored[0] < stored[1] // 20 and zlib.decompress(stored[2]) == data, 'stored zlib-compressed')
    db.close()
    check(a.upload(data, sha=bytes(32))[0] == accounts.BAD_REQUEST, 'upload: a checksum mismatch is refused')
    check(a.upload(data, size=len(data) - 1)[0] == accounts.BAD_REQUEST, 'upload: more bytes than announced refused')
    check(a.upload(bytes(CAP + 1))[0] == accounts.TOO_LARGE, 'upload: over cloud_bytes refused before the transfer')
    check(a.download()[1][1] == data, 'refused uploads left the slot unchanged')
    b = Cloud(ip, 'bravo', 'bravo-pw')
    check(b.simple(client.OP_CLOUD_INFO)[1] == [b'0'], 'slots are per account')
    check(a.simple(client.OP_CLOUD_DELETE)[0] == accounts.OK and a.simple(client.OP_CLOUD_INFO)[1] == [b'0'] and
          a.simple(client.OP_CLOUD_DELETE)[0] == accounts.EMPTY, 'delete: the slot is gone')
    s = Cloud(ip, 'spammer', 'spammer-pw')
    results = [s.simple(client.OP_CLOUD_INFO)[0] for _ in range(16)]
    check(results[:15] == [accounts.OK] * 15 and results[15] == accounts.LIMITED, 'rate limit: cloud_ops per hour')


def main():
    binary = sys.argv[1]
    keep = Path(sys.argv[sys.argv.index('--keep') + 1]) if '--keep' in sys.argv else None
    if '--measure' in sys.argv:
        folder = Path(sys.argv[sys.argv.index('--measure') + 1])
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            saves, run = device(binary, work, 'measure')
            shutil.copytree(folder, saves)
            for profile in sorted(p.name for p in (saves / 'Profiles').iterdir() if p.is_dir()):
                bundle = work / 'bundle'
                out, code = run('127.0.0.1', 'x', 'x', 'pack', profile, str(bundle))
                if code == 0:
                    raw = sum(len(v) for v in files(saves / 'Profiles' / profile).values())
                    stored = len(zlib.compress(bundle.read_bytes(), 9))
                    print(f'{profile}: files {raw} bytes, bundle {out[1]} bytes ({out[2]} files), '
                          f'stored {stored} bytes (zlib 9)')
        return
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        migration(work)
        ip = '127.' + '.'.join(str(1 + secrets.randbelow(253)) for _ in range(3))
        cfg = work / 'local.ini'
        ports.use_free(ip)
        configure(cfg, ip, web_port=0)
        with open(cfg, 'a') as f:
            f.write(f'\n[limits]\ncloud_bytes = {CAP}\ncloud_ops = 15\nhandshakes_per_ip = 100\n')
        with open(work / 'server.log', 'w') as log, \
                subprocess.Popen([sys.executable, '-B', str(HERE / 'server.py'), str(cfg)], cwd=work,
                                 stdout=subprocess.PIPE, stderr=log, text=True) as server:
            try:
                if server.stdout.readline().strip() != 'WarriorSpy ready':
                    raise RuntimeError('server failed to start')
                server_checks(ip, work)
                two_devices(binary, ip, work, keep)
            except Exception:
                failures.append('exception')
                raise
            finally:
                server.terminate()
                server.wait(timeout=5)
                if failures:
                    print((work / 'server.log').read_text())
    if failures:
        print(f'{len(failures)} cross-save check(s) failed')
        sys.exit(1)
    print('cross-save: all checks passed')


def two_devices(binary, ip, work, keep):
    for nick in ('player', 'other'):
        status, _ = client.call(ip, client.OP_CREATE, GAME, nick, nick + '-pw1')
        assert status == accounts.OK, status
    saves_a, run_a = device(binary, work, 'a')
    saves_b, run_b = device(binary, work, 'b')
    # A: three profiles, ALPHA with Kilo in chapter 1, reports and replays; B: its own ALPHA and another profile
    checkpoint = Path(os.environ['FSW_TEST_CHECKPOINT']).read_bytes() if os.environ.get('FSW_TEST_CHECKPOINT') else None
    saves_fixture.write(saves_a, profiles=3, chapter=0, points=6, replays=4, checkpoint=checkpoint)
    saves_fixture.write(saves_b, profiles=2, chapter=2, points=1, replays=1)
    before_b = files(saves_b / 'Profiles' / 'ALPHA')
    out, code = run_a(ip, 'player', 'player-pw1', 'upload', 'ALPHA')
    check(code == 0 and out[0] == 'uploaded', 'device A uploaded ALPHA')
    out, code = run_b(ip, 'player', 'player-pw1', 'info')
    check(code == 0 and out[:2] == ['info', '1'] and out[3] == 'ALPHA' and out[5] == 'Linux',
          'device B sees the slot (profile, platform)')
    # Accounts made with admin.py (as on the website: 8 to 16 capitals and digits) use cross-save from the game with
    # the password typed in its 16-character field (9 like the real admin's, and the full 16).
    for nick, password in (('NINECHARS', 'R4D8F2J6L'), ('SIXTEEN', 'K7Q2M9X4T1V8B3N6')):
        made = subprocess.run([sys.executable, '-B', str(HERE / 'admin.py'), str(work / 'local.ini'), 'create', nick],
                              cwd=work, input=password + '\n', capture_output=True, text=True, timeout=60)
        out, code = run_b(ip, nick, password, 'info')
        check(made.returncode == 0 and code == 0 and out[:2] == ['info', '0'],
              f'{len(password)}-character admin.py password signs in for cross-save')
    out, code = run_b(ip, 'other', 'other-pw1', 'download')
    check(code == 2 and out[:2] == ['status', str(accounts.EMPTY)], 'another account has no slot')
    out, code = run_b(ip, 'player', 'wrong-pw', 'download')
    check(code == 2 and out[:2] == ['status', str(accounts.DENIED)], 'a wrong password downloads nothing')
    out, code = run_b(ip, 'player', 'player-pw1', 'download')
    check(code == 0 and out[:2] == ['installed', 'ALPHA'], 'device B downloaded and installed ALPHA')
    got = files(saves_b / 'Profiles' / 'ALPHA')
    want = files(saves_a / 'Profiles' / 'ALPHA')
    check(got == want, f'device B holds the same {len(want)} files as device A')
    backups = [p for p in (saves_b / 'Backup').iterdir() if p.name.startswith('ALPHA ')]
    check(len(backups) == 1 and files(backups[0]) == before_b, "device B's own ALPHA kept in Backup/")
    listed = (saves_b / 'Profiles-Settings').read_bytes()
    check(b'ALPHA' in listed and b'SQUAD02' in listed, "device B's profile list keeps its other profile")
    # a profile over the cap is refused before its transfer, the slot unchanged
    big = saves_a / 'Profiles' / 'SQUAD02'
    for i in range(4):
        (big / f'Replay-Big {i}').write_bytes(secrets.token_bytes(120000))
    out, code = run_a(ip, 'player', 'player-pw1', 'upload', 'SQUAD02')
    check(code == 2 and out[:2] == ['status', str(accounts.TOO_LARGE)], 'a profile over the cap: TOO_LARGE')
    out, code = run_b(ip, 'player', 'player-pw1', 'info')
    check(code == 0 and out[3] == 'ALPHA', 'the slot still holds ALPHA')
    if keep:
        shutil.rmtree(keep, ignore_errors=True)
        shutil.copytree(saves_b, keep)


if __name__ == '__main__':
    main()
