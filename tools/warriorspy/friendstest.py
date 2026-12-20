#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The friends list on a local WarriorSpy server: requests, accept, reject,
block, remove, withdraw, presence, game invites as join tokens (also into a
private room), expiry, guests, the command rate limit and the schema 2 -> 3
migration. Used by ctest (warriorspy_friends)."""
import socket
import sqlite3
import subprocess
import sys
import tempfile
import time
from pathlib import Path
import secrets

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from configure import configure, TITLE_KEY  # noqa: E402
from protocol import ChatStream  # noqa: E402
import accounts  # noqa: E402
import client  # noqa: E402
import ports  # noqa: E402

GAME = b'fswps2pal'
ONLINE, PLAYING, VOICE, JOINABLE = 0x1, 0x2, 0x8, 0x10
SENTINVITE, RECEIVEDINVITE, ACCEPTED, REJECTED = 0x4000000, 0x8000000, 0x10000000, 0x20000000
SENTREQUEST, RECEIVEDREQUEST = 0x40000000, 0x80000000
FRIEND_OPS = 3
failures = []


def check(ok, what):
    print(('ok   ' if ok else 'FAIL ') + what, flush=True)
    if not ok:
        failures.append(what)


class Player:
    """A signed-in Peer connection that keeps the newest pushed list."""

    def __init__(self, ip, nick=None, password=None):
        self.sock = socket.create_connection((ip, ports.port('chat')), 5)
        self.sock.sendall(b'CRYPT des 1 fswps2pal\r\n')
        line = b''
        while not line.endswith(b'\r\n'):
            line += self.sock.recv(1)
        _, _, _, a, b = line.split()
        self.tx, self.rx = ChatStream(a, TITLE_KEY.encode()), ChatStream(b, TITLE_KEY.encode())
        self.buffer = b''
        self.friends, self.partial, self.replies, self.tokens, self.other = {}, {}, [], [], []
        self.id = 0
        if nick is None:
            self.nick = 'fswps2' + str(secrets.randbelow(10 ** 9))
        else:
            status, values = client.call(ip, client.OP_LOGIN, GAME, nick, password)
            assert status == accounts.OK, status
            self.id, self.nick, ticket = int(values[0]), values[1].decode(), values[2]
            self.send(f'LOGIN 0 * {ticket.hex()} :{nick}@{nick}@ps2.fsw.com')
            self.expect('707')
        self.send('NICK ' + self.nick)
        self.expect('001')

    def send(self, line):
        self.sock.sendall(self.tx.apply((line + '\r\n').encode()))

    def line(self, timeout):
        self.sock.settimeout(timeout)
        while b'\r\n' not in self.buffer:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise ConnectionError('closed')
            self.buffer += self.rx.apply(chunk)
        line, self.buffer = self.buffer.split(b'\r\n', 1)
        return line.decode()

    def pump(self, timeout=5):
        """Drain through an ordered reply, including list pushes from earlier commands."""
        self.send('USRIP')
        deadline = time.monotonic() + timeout
        while (remaining := deadline - time.monotonic()) > 0:
            parts = self.line(remaining).split(' ')
            code = parts[1] if len(parts) > 1 else ''
            if code == '302':
                return
            if code == '820':
                self.partial[int(parts[3])] = (parts[4], int(parts[5]), int(parts[6]), int(parts[7]))
            elif code == '821':
                self.friends, self.partial = self.partial, {}
            elif code == '822':
                self.replies.append((parts[3], int(parts[4]), int(parts[5])))
            elif code == '823':
                self.tokens.append((int(parts[3]), parts[4], parts[5]))
            else:
                self.other.append(' '.join(parts))
        raise TimeoutError('waiting for USRIP reply')

    def expect(self, code, timeout=5):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            parts = self.line(timeout).split(' ')
            if len(parts) > 1 and parts[1] == code:
                return parts
            if len(parts) > 1 and parts[1] in ('820', '821', '822', '823'):
                continue
        raise TimeoutError(code)

    def command(self, line):
        self.replies.clear()
        self.send(line)
        self.pump()
        return self.replies[-1][1] if self.replies else None

    def flags(self, other):
        entry = self.friends.get(other.id)
        return entry[1] if entry else None

    def sign_out(self):
        """Wait for the server to drop our presence before checking another socket or signing back in."""
        self.send('QUIT')
        while self.sock.recv(4096):
            pass
        self.close()

    def close(self):
        self.sock.close()


def migration(work):
    path = Path(work) / 'old.sqlite3'
    store = accounts.Accounts(str(path), cost=10)
    with store.db:
        store.db.execute('DROP TABLE friends')
        store.db.execute('DROP TABLE invites')
        store.db.execute('PRAGMA user_version = 2')
    store.db.close()
    store = accounts.Accounts(str(path), cost=10)
    names = {row[0] for row in store.db.execute("SELECT name FROM sqlite_master WHERE type='table'")}
    version = store.db.execute('PRAGMA user_version').fetchone()[0]
    check(version == accounts.SCHEMA >= 3 and {'friends', 'invites'} <= names, 'schema 2 database migrated')


def main():
    with tempfile.TemporaryDirectory() as work:
        migration(work)
        ip = '127.' + '.'.join(str(1 + secrets.randbelow(253)) for _ in range(3))
        cfg = Path(work) / 'local.ini'
        configure(cfg, ip, web_port=ports.use_free(ip))
        with open(cfg, 'a') as f:
            # Leave room for the USRIP barriers independently of the friend command limit.
            f.write(f'\n[limits]\ninvite_seconds = 3\nfriend_ops = {FRIEND_OPS}\nchat_lines = 60\n')
        log = open(Path(work) / 'server.log', 'w')
        server = subprocess.Popen([sys.executable, '-B', str(HERE / 'server.py'), str(cfg)], cwd=work,
                                  stdout=subprocess.PIPE, stderr=log, text=True)
        try:
            if server.stdout.readline().strip() != 'WarriorSpy ready':
                raise RuntimeError('server failed to start')
            run(ip)
        finally:
            server.terminate()
            server.wait(timeout=5)
            log.close()
            if failures:
                print((Path(work) / 'server.log').read_text())
    if failures:
        print(f'{len(failures)} failures')
        sys.exit(1)
    print('all friends checks passed')


def run(ip):
    for nick in ('alpha', 'bravo', 'charlie'):
        status, _ = client.call(ip, client.OP_CREATE, GAME, nick, nick + '-pass')
        assert status == accounts.OK
    a, b, c = (Player(ip, n, n + '-pass') for n in ('alpha', 'bravo', 'charlie'))
    for p in (a, b, c):
        p.send('JOIN #GSP!fswps2pal')
        p.pump()

    guest = Player(ip)
    check(guest.command('FRIENDS') == 2 and guest.command('FRIEND ADD alpha') == 2, 'a guest has no friends list')
    guest.close()

    a.send('FRIENDS')
    a.pump()
    check(a.friends == {}, 'an empty list ends with 821')
    check(a.command('FRIEND ADD nobody') == 1, 'unknown name refused')
    check(a.command('FRIEND ADD ALPHA') == 2, 'no request to oneself')
    check(a.command('FRIEND ADD BRAVO') == 0, 'request by name (any case)')
    b.pump()
    check(a.flags(b) == SENTREQUEST and a.friends[b.id][0] == 'bravo', 'sender lists a sent request')
    check(b.flags(a) == RECEIVEDREQUEST, 'recipient gets the request pushed')
    check(a.command(f'FRIEND REMOVE {b.id}') == 0, 'withdraw a request')
    b.pump()
    check(b.id not in a.friends and a.id not in b.friends, 'withdrawn request gone on both sides')
    a.command('FRIEND ADD bravo')
    check(b.command(f'FRIEND REJECT {a.id}') == 0, 'decline a request')
    a.pump()
    check(b.id not in a.friends and a.id not in b.friends, 'declined request gone on both sides')
    a.command('FRIEND ADD bravo')
    check(b.command(f'FRIEND ACCEPT {a.id}') == 0, 'accept a request')
    a.pump()
    check(a.flags(b) == ONLINE and b.flags(a) == ONLINE, 'friends see each other online')
    check(a.friends[b.id][2] == 1, 'presence: in the title lobby')

    # Block: charlie's request declined for good; no new request, no invite.
    c.command('FRIEND ADD alpha')
    a.pump()
    check(a.flags(c) == RECEIVEDREQUEST, 'second request listed')
    check(a.command(f'FRIEND BLOCK {c.id}') == 0, 'block a request')
    c.pump()
    check(c.id not in a.friends and a.id not in c.friends, 'blocked request gone')
    check(c.command('FRIEND ADD alpha') == 2, 'blocked player cannot ask again')
    check(c.command(f'INVITE {a.id}') in (1, 2), 'blocked player cannot invite')

    # Presence: a mission, voice and appear offline.
    a.command('PRESENCE 1 -123 1 1')
    b.pump()
    check(b.flags(a) == ONLINE | VOICE, 'voice flag; no mission outside a room')
    room = '#GSP!fswps2pal!MqJ1h4N9cM'
    a.send(f'JOIN {room} secret')
    a.pump()
    b.pump()
    check(b.flags(a) == ONLINE | VOICE | PLAYING and b.friends[a.id][2:] == (3, 0xffffff85),
          'playing a mission in a room, with its CRC')
    a.command('PRESENCE 0 -123 0 1')
    b.pump()
    check(b.flags(a) == ONLINE and b.friends[a.id][2] == 2, 'private room: online, not joinable')

    # Invite into the private room: the token admits the friend once.
    check(a.command(f'INVITE {b.id}') == 0, 'invite a friend')
    b.pump()
    check(a.flags(b) == ONLINE | SENTINVITE, 'inviter sees the sent invite')
    check(b.flags(a) == ONLINE | RECEIVEDINVITE | JOINABLE, 'invitee sees a joinable invite')
    check(b.command(f'ANSWER {a.id} 1') == 0 and b.tokens and b.tokens[-1][1] == 'alpha', 'accept returns a token')
    token = b.tokens[-1][2]
    b.send(f'JOIN {room} ~{"0" * 24}')
    b.pump()
    check(any(' 475 ' in line for line in b.other), 'forged token refused')
    b.send(f'JOIN {room} wrong')
    b.pump()
    check(sum(' 475 ' in line for line in b.other) == 2, 'room password still required without the token')
    b.other.clear()
    b.send(f'JOIN {room} {token}')
    b.pump()
    a.pump()
    check(any(' 366 ' in line for line in b.other), 'token admits the invitee into the private room')
    check(a.flags(b) & ACCEPTED and b.friends[a.id][2] == 2, 'inviter sees the accepted invite')
    b.send(f'PART {room}')
    b.pump()
    a.pump()

    # Public room: joinable from the list; an invite can be declined or withdrawn.
    a.send(f'PART {room}')
    a.pump()
    room2 = '#GSP!fswps2pal!Mh4N9cP3lM'
    a.send(f'JOIN {room2}')
    a.pump()
    b.pump()
    check(b.flags(a) == ONLINE | JOINABLE, 'public room with one player is joinable')
    a.command(f'INVITE {b.id}')
    check(b.command(f'ANSWER {a.id} 0') == 0, 'decline an invite')
    a.pump()
    check(a.flags(b) == ONLINE | SENTINVITE | REJECTED, 'inviter sees the declined invite')
    b.pump()
    check(b.flags(a) == ONLINE | JOINABLE, "declined invitation gone, public room still joinable")
    a.command(f'INVITE {b.id}')
    check(a.command(f'UNINVITE {b.id}') == 0, 'withdraw an invite')
    b.pump()
    check(not b.flags(a) & RECEIVEDINVITE, 'withdrawn invite gone')
    a.command(f'INVITE {b.id}')
    time.sleep(4)
    a.command('PRESENCE 0 0 0 1')
    b.pump()
    check(not b.flags(a) & RECEIVEDINVITE and b.command(f'ANSWER {a.id} 1') == 1, 'invite expires')
    a.command(f'INVITE {b.id}')
    a.send(f'PART {room2}')
    a.pump()
    b.pump()
    check(b.flags(a) == ONLINE, 'leaving the room ends its invites')

    a.command('PRESENCE 0 0 0 0')
    b.pump()
    check(b.flags(a) == 0, 'appear offline')
    a.command('PRESENCE 0 0 0 1')
    a.sign_out()
    b.pump()
    check(b.flags(a) == 0, 'signed out: offline')

    burst = '\r\n'.join([f'FRIEND REMOVE {a.id}'] * 36)
    c.replies.clear()
    start = time.monotonic()
    c.send(burst)
    c.pump()
    check(len(c.replies) == 36 and any(status == 4 for _, status, _ in c.replies), 'friend commands are rate limited')
    # Count refills over the entire interval so a slow login can earn tokens.
    first = c.replies
    c.sign_out()
    c = Player(ip, 'charlie', 'charlie-pass')
    c.send(burst)
    c.pump()
    allowance = FRIEND_OPS * (10 + time.monotonic() - start)
    charged = sum(status != 4 for _, status, _ in first + c.replies)
    check(len(c.replies) == 36 and charged <= allowance, 'reconnecting keeps the account rate limit')

    a = Player(ip, 'alpha', 'alpha-pass')
    check(a.command(f'FRIEND REMOVE {b.id}') == 0, 'remove a friend')
    b.pump()
    check(b.id not in a.friends and a.id not in b.friends, 'removed friend gone on both sides')
    for p in (a, b, c):
        p.close()


if __name__ == '__main__':
    main()
