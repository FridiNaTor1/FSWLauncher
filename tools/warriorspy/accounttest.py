#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Account checks on a private loopback address in internet mode: the game
client's encrypted registration and sign-in (fsw/tests/account_tests.cpp),
server key pinning and trust on first use, migration of an account from
before the encrypted channel, the website (sign in, rename, password,
sign out, CSRF, origin, lockout, rate limit) and a renamed player as
others see them in the game list. Used by ctest (warriorspy_accounts).

  accounttest.py <account_tests binary> [--keep DIR]  (--keep: leave the server running data in DIR)"""
import hashlib
import http.client
from pathlib import Path
import re
import secrets
import sqlite3
import subprocess
import sys
import tempfile
import urllib.parse

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from accounts import LEGACY, SCHEMA, derive  # noqa: E402
from configure import configure, TITLE_KEY  # noqa: E402
import client  # noqa: E402
import ports  # noqa: E402
from protocol import ChatStream  # noqa: E402

GAME = b'fswps2pal'
failures = []


def check(ok, what):
    print(('ok   ' if ok else 'FAIL ') + what, flush=True)
    if not ok:
        failures.append(what)


class Chat:
    """Peer on TCP 6667 with the original stream cipher."""

    def __init__(self, ip):
        import socket
        self.sock = socket.create_connection((ip, ports.port('chat')), 5)
        self.sock.sendall(b'CRYPT des 1 fswps2pal\r\n')
        line = b''
        while not line.endswith(b'\r\n'):
            line += self.sock.recv(1)
        _, _, _, a, b = line.split()
        self.tx, self.rx = ChatStream(a, TITLE_KEY.encode()), ChatStream(b, TITLE_KEY.encode())
        self.buffer = b''

    def send(self, line):
        self.sock.sendall(self.tx.apply((line + '\r\n').encode()))

    def read(self):
        while b'\r\n' not in self.buffer:
            chunk = self.sock.recv(4096)
            if not chunk:
                return None
            self.buffer += self.rx.apply(chunk)
        line, self.buffer = self.buffer.split(b'\r\n', 1)
        return line.decode()

    def close(self):
        self.sock.close()


class Browser:
    """A cookie jar and the forms' CSRF tokens over plain HTTP."""

    def __init__(self, host, port):
        self.host, self.port, self.cookies = host, port, {}
        self.last = None

    def request(self, method, path, form=None, headers=None):
        conn = http.client.HTTPConnection(self.host, self.port, timeout=10)
        sent = dict(headers or {})
        if self.cookies:
            sent['Cookie'] = '; '.join(f'{k}={v}' for k, v in self.cookies.items())
        body = None
        if form is not None:
            body = urllib.parse.urlencode(form)
            sent['Content-Type'] = 'application/x-www-form-urlencoded'
        conn.request(method, path, body, sent)
        reply = conn.getresponse()
        text = reply.read()
        cookies = reply.headers.get_all('Set-Cookie') or []
        for line in cookies:
            name, _, rest = line.partition('=')
            value = rest.split(';')[0]
            if 'Max-Age=0' in line:
                self.cookies.pop(name, None)
            else:
                self.cookies[name] = value
        conn.close()
        self.last = (reply.status, reply.headers, text.decode('utf-8', 'replace'), cookies)
        return self.last

    def get(self, path):
        return self.request('GET', path)

    def post(self, path, form, headers=None):
        return self.request('POST', path, form, headers)

    def csrf(self, page_text):
        found = re.search(r'name="csrf" value="([0-9a-f]+)"', page_text)
        return found.group(1) if found else ''


def main():
    binary = sys.argv[1]
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        ip = '127.' + '.'.join(str(1 + secrets.randbelow(253)) for _ in range(3))
        cfg = work / 'server.ini'
        web_port = ports.use_free(ip)
        configure(cfg, ip, internet=True, log=str(work / 'server.log'), web_bind=ip, web_port=web_port)
        text = cfg.read_text().replace('allow=any', 'allow=any\npassword_cost=12').replace(
            'accounts_per_hour=3', 'accounts_per_hour=20\nlogin_failures=12\nweb_requests=40\nhandshakes_per_ip=50')
        cfg.write_text(text)
        # An account from before the encrypted channel: the original MD5-digest verifier, schema 1.
        db = sqlite3.connect(work / 'accounts.sqlite3')
        db.execute('''CREATE TABLE accounts (id INTEGER PRIMARY KEY, game BLOB, nick TEXT COLLATE NOCASE,
                      salt BLOB, verifier BLOB, UNIQUE(game,nick))''')
        salt = secrets.token_bytes(16)
        db.execute('INSERT INTO accounts(game,nick,salt,verifier) VALUES(?,?,?,?)',
                   (GAME, 'OLDTIMER', salt, derive(b'OLDPASS1', salt, LEGACY)))
        db.commit()
        db.close()
        with subprocess.Popen([sys.executable, '-B', str(HERE / 'server.py'), str(cfg)], cwd=work,
                              stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True) as server:
            try:
                check(server.stdout.readline().strip() == 'WarriorSpy ready', 'server starts in internet mode')
                run_checks(binary, work, cfg, ip)
            finally:
                server.terminate()
                server.wait(timeout=5)
        capitals_checks(work)
        log = (work / 'server.log').read_text()
        check('password verifier upgraded' in log and 'renamed on the website' in log, 'account events logged')
        check('OLDPASS1' not in log and 'NEWPASS77' not in log and 'ALPHAPW1' not in log, 'no password in the log')
    print('FAILED: ' + '; '.join(failures) if failures else 'all account checks passed')
    return 1 if failures else 0


def capitals_checks(work):
    """In process: the game sign-in's lower-case password counts one failure, not one per candidate."""
    import asyncio
    import server
    from accounts import Accounts
    accounts = Accounts(str(work / 'capitals.sqlite3'), cost=12)
    service = server.Service({GAME: b'key'}, accounts, server.Limits(None), True, secrets.token_bytes(32))
    check(service.typed(b'abc1') == [b'abc1', b'ABC1'] and service.typed(b'ABC1') == [b'ABC1'],
          'game sign-in candidates: as sent, then capitals')

    async def run():
        salt, kind, verifier = accounts.verifier(b'CAPS1234')
        accounts.create(GAME, 'CAPS', salt, kind, verifier)
        ok = await service.check_password('10.0.0.1', GAME, 'caps', service.typed(b'caps1234'))
        wrong = await service.check_password('10.0.0.1', GAME, 'caps', service.typed(b'caps9999'))
        return ok, wrong

    ok, wrong = asyncio.run(run())
    check(ok[0] == 0 and ok[1]['nick'] == 'CAPS' and wrong[0] != 0, 'lower-case name and password match capitals')
    check(service.failures.count('10.0.0.1') == 1, 'a refused lower-case password counts one failure')
    accounts.db.close()


def run_checks(binary, work, cfg, ip):
    def game(*args, options=()):
        result = subprocess.run([binary, ip, TITLE_KEY, *options, *args], capture_output=True, text=True, timeout=60)
        return result.returncode, result.stdout.strip()

    key = subprocess.run([sys.executable, '-B', str(HERE / 'server.py'), '--public-key', str(cfg)], cwd=work,
                         capture_output=True, text=True, check=True).stdout.strip()
    check(re.fullmatch('[0-9a-f]{64}', key) is not None, 'server.py --public-key prints the account key')

    # --- the game client -------------------------------------------------
    code, out = game('create', 'ALPHA', 'ALPHAPW1')
    check(code == 0 and out.startswith('id '), f'encrypted registration ({out})')
    alpha = int(out.split()[1]) if code == 0 else 0
    check(game('create', 'BRAVO', 'BRAVOPW1')[0] == 0, 'second account')
    out = game('create', 'alpha', 'OTHER')[1]
    check(out == 'error: That username is taken.', f'taken name refused ({out})')
    code, out = game('login', 'ALPHA', 'ALPHAPW1')
    check(code == 0 and out == f'id {alpha} nick ALPHA', f'encrypted sign-in and Peer ticket ({out})')
    check(game('login', 'ALPHA', 'WRONG')[1] == 'error: Wrong username or password.', 'wrong password refused')
    check(game('login', 'NOBODY', 'WRONG')[1] == 'error: Wrong username or password.', 'unknown name refused')
    # Account passwords are capitals (the game's keyboard, the website, admin.py): a client whose system keyboard
    # let lower case through still signs in, and the name matches in any case (unique without case).
    code, out = game('login', 'alpha', 'alphapw1')
    check(code == 0 and out == f'id {alpha} nick ALPHA', f'game sign-in typed in lower case ({out})')
    status, values = client.call(ip, client.OP_LOGIN, GAME, 'Alpha', 'alphaPw1')
    check(status == 0 and values[1] == b'ALPHA', 'mixed-case sign-in returns the account\'s spelling')
    status, values = client.call(ip, client.OP_CLOUD_INFO, GAME, 'alpha', 'alphapw1')
    check(status == 0 and values == [b'0'], f'cross-save sign-in typed in lower case ({status}, {values})')
    check(game('login', 'ALPHA', 'alphapw2')[1] == 'error: Wrong username or password.',
          'wrong lower-case password refused')
    check(game('login', 'ALPHA', 'ALPHAPW1', options=('--key', key))[0] == 0, 'pinned server key accepted')
    code, out = game('login', 'ALPHA', 'ALPHAPW1', options=('--key', secrets.token_hex(32)))
    check(code == 2 and 'key does not match' in out, 'other server key refused before the password is sent')
    known = work / 'known.txt'
    check(game('login', 'ALPHA', 'ALPHAPW1', options=('--known', str(known)))[0] == 0 and
          known.read_text().split() == [ip, key], 'first use remembers the server key')
    check(game('login', 'ALPHA', 'ALPHAPW1', options=('--known', str(known)))[0] == 0, 'remembered key accepted')
    known.write_text(f'{ip} {secrets.token_hex(32)}\n')
    code, out = game('login', 'ALPHA', 'ALPHAPW1', options=('--known', str(known)))
    check(code == 2 and 'key does not match' in out, 'changed server key refused')

    # Migration: the old verifier is checked once and replaced.
    code, out = game('login', 'OLDTIMER', 'OLDPASS1')
    check(code == 0 and out == 'id 1 nick OLDTIMER', f'account from before the encrypted channel signs in ({out})')
    with sqlite3.connect(work / 'accounts.sqlite3') as db:
        row = db.execute("SELECT scheme, created, email FROM accounts WHERE nick='OLDTIMER'").fetchone()
        version = db.execute('PRAGMA user_version').fetchone()[0]
    check(row[0] == 'scrypt$12$8$2' and version == SCHEMA,
          f'old verifier upgraded, current schema ({row[0]}, {version})')
    check(game('login', 'OLDTIMER', 'OLDPASS1')[0] == 0, 'upgraded account signs in again')

    # Protocol: a damaged record gets no reply; a stale ticket does not log in.
    channel = client.Channel(ip)
    sealed = bytearray(client.seal.seal(channel.outbound, client.nonce(0), bytes([2]) + b'\x09fswps2pal\x05ALPHA\x08ALPHAPW1'))
    sealed[3] ^= 1
    channel.send_raw(bytes(sealed))
    check(channel.reply() is None, 'damaged request closed without a reply')
    channel.close()
    status, values = client.call(ip, client.OP_LOGIN, GAME, 'ALPHA', 'ALPHAPW1')
    check(status == 0 and len(values) == 3 and len(values[2]) == 32, 'login reply carries id, name and ticket')
    for attempt in range(2):
        chat = Chat(ip)
        chat.send(f'LOGIN 0 * {values[2].hex()} :ALPHA@ALPHA@ps2.fsw.com')
        reply = chat.read() or ''
        chat.close()
        check((' 707 ' in reply) if attempt == 0 else (' 464 ' in reply),
              'ticket redeemed once' if attempt == 0 else 'used ticket refused')

    # --- the website -----------------------------------------------------
    web = Browser(ip, ports.web)
    status, headers, page, _ = web.get('/')
    check(status == 200 and '/static/logo.png' in page and 'How to play online' in page, 'home page')
    check("default-src 'none'" in headers['Content-Security-Policy'] and headers['X-Frame-Options'] == 'DENY' and
          'max-age' in headers.get('Strict-Transport-Security', ''), 'security headers')
    status, headers, _, _ = web.get('/static/logo.png')
    check(status == 200 and headers['Content-Type'] == 'image/png', 'logo served')
    check(web.get('/nothing')[0] == 404 and web.get('/../server.py')[0] == 404, 'unknown paths 404')
    status, headers, _, _ = web.get('/account')
    check(status == 303 and headers['Location'] == '/login', 'account page needs a session')
    status, _, page, cookies = web.get('/login')
    check(status == 200 and any(c.startswith('__Host-wscsrf=') and 'Secure' in c and 'HttpOnly' in c and
                                'SameSite=Strict' in c for c in cookies), 'sign-in form sets a secure CSRF cookie')
    token = web.csrf(page)
    check(web.post('/login', {'nick': 'ALPHA', 'password': 'ALPHAPW1'})[0] == 403, 'sign-in without CSRF token refused')
    check(web.post('/login', {'nick': 'ALPHA', 'password': 'ALPHAPW1', 'csrf': token},
                   {'Origin': 'https://evil.example'})[0] == 403, 'cross-site sign-in refused')
    check(web.post('/login', {'nick': 'ALPHA', 'password': 'ALPHAPW1', 'csrf': token},
                   {'Sec-Fetch-Site': 'cross-site'})[0] == 403, 'cross-site fetch refused')
    status, _, page, _ = web.post('/login', {'nick': 'ALPHA', 'password': 'NOPE', 'csrf': token})
    check(status == 400 and 'Wrong username or password' in page, 'website wrong password')
    token = web.csrf(page)
    status, headers, _, cookies = web.post('/login', {'nick': 'alpha', 'password': 'alphapw1', 'csrf': token},
                                           {'Origin': f'https://{ip}:{ports.web}'})
    check(status == 303 and headers['Location'] == '/account' and
          any(c.startswith('__Host-wsid=') and 'Secure' in c and 'HttpOnly' in c for c in cookies),
          'website sign-in (typed in lower case) sets a secure session cookie')
    with sqlite3.connect(work / 'accounts.sqlite3') as db:
        stored = [r[0] for r in db.execute('SELECT id FROM sessions')]
    check(stored and all(len(s) == 32 and s.hex() != web.cookies.get('__Host-wsid') for s in stored),
          'sessions stored as hashes')
    status, _, page, _ = web.get('/account')
    check(status == 200 and '>ALPHA<' in page and f'<dd>{alpha}</dd>' in page, 'account page')
    csrf = web.csrf(page)
    check(web.post('/account/name', {'nick': 'Sergeant', 'password': 'ALPHAPW1'})[0] == 403,
          'rename without CSRF token refused')
    for name, password, message in (('9lives', 'ALPHAPW1', 'starting with a letter'),
                                     ('bad_name', 'ALPHAPW1', 'letters and digits'),
                                     ('fswps2123', 'ALPHAPW1', 'reserved for guests'),
                                     ('bravo', 'ALPHAPW1', 'taken'), ('Sergeant', 'WRONG', 'current password is wrong')):
        status, _, page, _ = web.post('/account/name', {'nick': name, 'password': password, 'csrf': csrf})
        check(status == 400 and message in page, f'rename to {name!r} refused: {message}')
    status, headers, _, _ = web.post('/account/name', {'nick': 'Sergeant', 'password': 'ALPHAPW1', 'csrf': csrf})
    check(status == 303 and headers['Location'] == '/account?done=name', 'rename')
    status, _, page, _ = web.get('/account?done=name')
    check('>Sergeant<' in page and 'Sign in to the game with the new name' in page and
          'choose a new username again on' in page, 'renamed, cooldown shown')
    status, _, page, _ = web.post('/account/name', {'nick': 'Major', 'password': 'ALPHAPW1', 'csrf': csrf})
    check(status == 400 and 'changed your username recently' in page, 'rename cooldown')

    # The new name in the game: sign-in returns the account's spelling, and others see it.
    check(game('login', 'ALPHA', 'ALPHAPW1')[1] == 'error: Wrong username or password.', 'old name no longer signs in')
    code, out = game('login', 'SERGEANT', 'ALPHAPW1')
    check(code == 0 and out == f'id {alpha} nick Sergeant', f'new name signs in, same account id ({out})')
    host = subprocess.Popen([binary, ip, TITLE_KEY, 'host', 'SERGEANT', 'ALPHAPW1'], stdout=subprocess.PIPE, text=True)
    hosting = host.stdout.readline().strip()
    code, out = game('join', 'BRAVO', 'BRAVOPW1', 'Sergeant')
    host_out = host.communicate(timeout=30)[0].strip()
    check(hosting == 'hosting as Sergeant' and 'listed Sergeant' in out and 'players Sergeant BRAVO' in out and
          host_out == 'players Sergeant BRAVO', f'renamed player in the game list and room ({out!r}, {host_out!r})')

    # Passwords: rules, then a change signs out the other browser.
    other = Browser(ip, ports.web)
    page = other.get('/login')[2]
    other.post('/login', {'nick': 'Sergeant', 'password': 'ALPHAPW1', 'csrf': other.csrf(page)})
    check(other.get('/account')[0] == 200, 'second browser signed in')
    for new, confirm, current, message in (('NEWPASS77', 'NEWPASS78', 'ALPHAPW1', 'do not match'),
                                           ('SHORT1', 'SHORT1', 'ALPHAPW1', '8 to 16'),
                                           ('PASS-WORD9', 'PASS-WORD9', 'ALPHAPW1', 'letters and digits'),
                                           ('PASSWORD', 'PASSWORD', 'ALPHAPW1', 'less predictable'),
                                           ('SERGEANT12', 'SERGEANT12', 'ALPHAPW1', 'less predictable'),
                                           ('NEWPASS77', 'NEWPASS77', 'WRONGPW', 'current password is wrong')):
        status, _, page, _ = web.post('/account/password', {'new': new, 'confirm': confirm, 'current': current,
                                                            'csrf': csrf})
        check(status == 400 and message in page, f'password {new!r} refused: {message}')
    status, headers, _, _ = web.post('/account/password', {'new': 'newpass77', 'confirm': 'NEWPASS77',
                                                          'current': 'ALPHAPW1', 'csrf': csrf})
    check(status == 303 and headers['Location'] == '/account?done=password', 'password changed')
    check(other.get('/account')[0] == 303, 'other browser signed out by the change')
    status, _, page, _ = web.get('/account?done=password')
    check(status == 200 and 'Your password was changed' in page, 'this browser keeps a fresh session')
    check(game('login', 'SERGEANT', 'ALPHAPW1')[0] == 2 and game('login', 'SERGEANT', 'NEWPASS77')[0] == 0,
          'game signs in with the new password only')
    csrf = web.csrf(page)
    check(web.post('/logout', {'csrf': 'x' * 64})[0] == 403, 'sign-out without the CSRF token refused')
    status, headers, _, _ = web.post('/logout', {'csrf': csrf})
    check(status == 303 and web.get('/account')[0] == 303, 'signed out')
    with sqlite3.connect(work / 'accounts.sqlite3') as db:
        left = db.execute('SELECT COUNT(*) FROM sessions').fetchone()[0]
    check(left == 0, 'no sessions left after sign-out and password change')

    # Lockout: shared by the website and the game.
    lock = Browser(ip, ports.web)
    page = lock.get('/login')[2]
    statuses = []
    for _ in range(25):
        status, _, page, _ = lock.post('/login', {'nick': 'BRAVO', 'password': 'GUESS', 'csrf': lock.csrf(page)})
        statuses.append(status)
        if status == 429:
            break
    check(statuses[-1] == 429 and 'Too many failed sign-ins' in page, f'website lockout ({len(statuses)} tries)')
    check(game('login', 'BRAVO', 'BRAVOPW1')[1] == 'error: Too many attempts. Wait ten minutes and try again.',
          'game sign-in locked too')
    # Request rate per address.
    statuses = [Browser(ip, ports.web).get('/static/icon.png')[0] for _ in range(400)]
    check(429 in statuses and statuses[0] == 200, 'website request rate limited')


if __name__ == '__main__':
    sys.exit(main())
