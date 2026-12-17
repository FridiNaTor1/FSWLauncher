#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The game version check at sign-in and the restart announcement (versions.py, server.py, the game client
fsw/tests/account_tests.cpp) on private loopback servers. Used by ctest (warriorspy_versions).

  versiontest.py <account_tests binary>

Checks: version parsing; versions.PROTOCOL agrees with fsw::coop::protocolVersion (compat.h); a server with
minimum 0.2.0 and newest release 0.3.0 (from the updater's latest file): an old game refused with UPDATE_REQUIRED
(the game shows its translated key), a game between allowed with the newer-version notice, a current game without
it, a build from before the check (no version) refused with DISABLED and told in its ticker; creation refused too;
the announced restart in NEWS for current games (the game's feed counts down) and not for old ones; a server from
before the check (no version fields): the game asks again without them and signs in, reads the news."""
import json
from pathlib import Path
import re
import secrets
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from configure import configure, TITLE_KEY  # noqa: E402
import client  # noqa: E402
import ports  # noqa: E402
import versions  # noqa: E402

GAME = b'fswps2pal'
failures = []
# A server from before the version check: CREATE / LOGIN with 3 fields and NEWS with 1 only.
OLD_SERVER = '''
import asyncio, sys
sys.path.insert(0, sys.argv[1])
import server
modern = server.Service.account_request
async def old(self, ip, request):
    fields, at = 0, 1
    while at < len(request):
        fields += 1
        at += 1 + request[at]
    if fields != (1 if request[0] == server.OP_NEWS else 3):
        return bytes([server.BAD_REQUEST])
    return await modern(self, ip, request)
server.Service.account_request = old
asyncio.run(server.main(server.Path(sys.argv[2])))
'''


def check(ok, what):
    print(('ok   ' if ok else 'FAIL ') + what, flush=True)
    if not ok:
        failures.append(what)


def unit_checks():
    check(versions.parse('0.3.1') == (0, 3, 1, 0) and versions.parse('v1.2') == (1, 2, 0, 0) and
          versions.parse('0.3.1-dev+g1234') == (0, 3, 1, 0) and versions.parse(b'2') == (2, 0, 0, 0),
          'version parsing')
    check(versions.parse('') is None and versions.parse('abc') is None and versions.parse('1..2') is None,
          'non-versions refused')
    check(versions.text((0, 3, 0, 0)) == '0.3.0' and versions.text((1, 2, 3, 4)) == '1.2.3.4', 'version text')
    compat = (HERE.parents[1] / 'fsw/network/compat.h').read_text()
    found = re.search(r'protocolVersion = (\d+);', compat)
    check(found and int(found.group(1)) == versions.PROTOCOL,
          'versions.PROTOCOL matches compat.h protocolVersion (raise MINIMUM_CLIENT with it)')
    with tempfile.TemporaryDirectory() as work:
        latest = Path(work) / 'latest.json'
        gate = versions.Gate({'minimum': '0.2'}, str(latest))
        check(gate.check(b'0.1.9')[0] == versions.UPDATE and gate.check(None)[0] == versions.UPDATE and
              gate.check(b'0.2.0')[0] == versions.OK, 'minimum from the config')
        latest.write_text(json.dumps({'latest': '0.4.1'}))
        check(gate.check(b'0.2.0') == (versions.NEWER, '0.4.1', '0.2.0'), 'newest from the updater file')
        check(gate.check(b'0.5.0')[0] == versions.OK, 'a build newer than the newest release is fine')
        check(not versions.Gate().refuses_unversioned(), 'the default minimum lets every build in')
        restart = Path(work) / 'restart.json'
        announced = versions.Restart(str(restart))
        check(announced.seconds(time.time()) is None, 'no restart announced')
        now = time.time()
        restart.write_text(json.dumps({'at': now + 600, 'version': '0.4.1'}))
        check(announced.seconds(now) == 600 and announced.seconds(now + 700) == 0, 'restart countdown')
        check(announced.seconds(now + 600 + versions.Restart.STALE + 1) is None, 'a stale announcement is ignored')


def start(work, ip, script=None, minimum='0.2.0'):
    cfg = work / 'server.ini'
    if cfg.exists():
        cfg.unlink()
    web_port = ports.use_free(ip)
    configure(cfg, ip, internet=True, log=str(work / 'server.log'), web_bind=ip, web_port=web_port)
    text = cfg.read_text().replace('allow=any', 'allow=any\npassword_cost=12').replace(
        'accounts_per_hour=3', 'accounts_per_hour=50\nhandshakes_per_ip=100')
    text += (f'\n[versions]\nminimum={minimum}\n\n[update]\nlatest_file={work / "latest.json"}\n'
             f'restart_file={work / "restart.json"}\n')
    cfg.write_text(text)
    command = [sys.executable, '-B', str(HERE / 'server.py'), str(cfg)] if script is None else \
        [sys.executable, '-B', '-c', script, str(HERE), str(cfg)]
    server = subprocess.Popen(command, cwd=work, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    check(server.stdout.readline().strip() == 'WarriorSpy ready', 'server starts' + (' (old)' if script else ''))
    return server


def stop(server):
    server.terminate()
    server.wait(timeout=5)


def main():
    binary = sys.argv[1]
    unit_checks()
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        ip = '127.' + '.'.join(str(1 + secrets.randbelow(253)) for _ in range(3))
        (work / 'latest.json').write_text(json.dumps({'latest': '0.3.0'}))

        def game(*args, version=None):
            options = ['--version', version] if version else []
            result = subprocess.run([binary, ip, TITLE_KEY, *options, *args], capture_output=True, text=True,
                                    timeout=60)
            return result.returncode, result.stdout.strip()

        def raw(op, *values):
            channel = client.Channel(ip)
            try:
                return channel.request(op, *values)
            finally:
                channel.close()

        def raw_plain(op, *values):
            channel = client.Channel(ip)
            try:
                return channel.request_raw(op, *values)
            finally:
                channel.close()

        server = start(work, ip)
        try:
            status, values = raw(client.OP_CREATE, GAME, b'ALPHA', b'ALPHAPW1', b'0.3.0', b'Linux')
            check(status == 0 and len(values) == 2 and values[1] == b'', f'versioned creation ({status} {values})')
            check(raw(client.OP_CREATE, GAME, b'BRAVO', b'BRAVOPW1', b'0.1.0', b'Linux') == (10, [b'0.3.0', b'0.2.0']),
                  'creation from an old game: UPDATE_REQUIRED + newest, minimum')
            check(raw(client.OP_CREATE, GAME, b'BRAVO', b'BRAVOPW1')[0] == 6,
                  'creation from a build without the check: DISABLED')
            status, values = raw(client.OP_LOGIN, GAME, b'ALPHA', b'ALPHAPW1')
            check(status == 6, 'sign-in from a build without the check: DISABLED (its "Online play is disabled.")')
            check(raw(client.OP_LOGIN, GAME, b'ALPHA', b'ALPHAPW1', b'0.1.5', b'PS Vita')[0] == 10,
                  'sign-in from an old game: UPDATE_REQUIRED')
            status, values = raw(client.OP_LOGIN, GAME, b'ALPHA', b'ALPHAPW1', b'0.2.0', b'Android')
            check(status == 0 and len(values) == 4 and values[3] == b'0.3.0', 'an allowed older game hears of 0.3.0')
            status, values = raw(client.OP_LOGIN, GAME, b'ALPHA', b'ALPHAPW1', b'0.3.0', b'Windows')
            check(status == 0 and len(values) == 4 and values[3] == b'', 'a current game: no notice')
            check(raw(client.OP_LOGIN, GAME, b'ALPHA', b'ALPHAPW1', b'0.3.0', b'\x01')[0] == 1,
                  'a malformed platform field is refused')
            plain = raw_plain(client.OP_NEWS, GAME)
            check(plain == b'\x00' + versions.OLD_CLIENT_NEWS.encode(), 'a build without the check: told in its ticker')
            plain = raw_plain(client.OP_NEWS, GAME, b'0.3.0')
            check(plain is not None and plain[:2] == b'\x00\x00' and plain[2:].startswith(b'Also Check'),
                  'NEWS with the version: no restart field, then the ticker')

            # The game client.
            code, out = game('login', 'ALPHA', 'ALPHAPW1', version='0.1.0')
            check(code == 2 and out == 'error: menu.port.online.UpdateRequired', f'game: update required ({out})')
            code, out = game('create', 'CHARLIE', 'CHARLIE1', version='0.1.0')
            check(code == 2 and out == 'error: menu.port.online.UpdateRequired', f'game: creation refused ({out})')
            code, out = game('login', 'ALPHA', 'ALPHAPW1', version='0.2.5')
            check(code == 0 and out.endswith(' nick ALPHA newer 0.3.0'), f'game: newer version notice ({out})')
            code, out = game('login', 'ALPHA', 'ALPHAPW1', version='0.3.0')
            check(code == 0 and out.endswith(' nick ALPHA'), f'game: current, no notice ({out})')
            code, out = game('news', version='0.3.0')
            check(code == 0 and out.startswith('news Also Check') and 'restart' not in out, f'game: news ({out})')

            # The announced restart.
            (work / 'restart.json').write_text(json.dumps({'at': time.time() + 900, 'version': '0.4.0'}))
            code, out = game('news', version='0.3.0')
            lines = out.splitlines()
            check(code == 0 and len(lines) == 2 and lines[0].startswith('news Also') and
                  re.fullmatch(r'restart (89\d|900)', lines[1]) is not None, f'game: news with the restart ({out})')
            code, out = game('restart', '10', version='0.3.0')
            check(code == 0 and re.fullmatch(r'restart (8[89]\d|900)', out) is not None,
                  f'game: the feed shows the countdown ({out})')
            plain = raw_plain(client.OP_NEWS, GAME)
            check(plain == b'\x00' + versions.OLD_CLIENT_NEWS.encode(), 'an old build ignores the restart')
            (work / 'restart.json').unlink()
        finally:
            stop(server)
        log = (work / 'server.log').read_text()
        check('sign-in refused for game version 0.1.5 (PS Vita)' in log and 'game version none' in log,
              'refusals logged with version and platform')

        # Minimum 0: builds without the check sign in as before (the default).
        server = start(work, ip, minimum='0')
        try:
            status, values = raw(client.OP_LOGIN, GAME, b'ALPHA', b'ALPHAPW1')
            check(status == 0 and len(values) == 3, 'minimum 0: an old build signs in with the old reply')
            plain = raw_plain(client.OP_NEWS, GAME)
            check(plain is not None and plain[1:].startswith(b'Also Check'), 'minimum 0: its ticker is the news')
        finally:
            stop(server)

        # A server from before the check: the game retries without the version.
        server = start(work, ip, script=OLD_SERVER, minimum='0')
        try:
            code, out = game('login', 'ALPHA', 'ALPHAPW1', version='0.3.0')
            check(code == 0 and out.endswith(' nick ALPHA'), f'old server: the game signs in after asking again ({out})')
            code, out = game('news', version='0.3.0')
            check(code == 0 and out.startswith('news Also Check'), f'old server: news ({out})')
        finally:
            stop(server)
    print('FAILED: ' + '; '.join(failures) if failures else 'all version checks passed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
