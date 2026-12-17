#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Internet-mode WarriorSpy checks on a private loopback address: abuse
limits (accounts, logins, chat flood, connections per address), malformed
input on every service, and the relay's authentication, replay window,
bandwidth cap and address checks. Used by ctest (warriorspy_server)."""
import hashlib
import hmac
from pathlib import Path
import secrets
import socket
import struct
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from configure import configure, TITLE_KEY  # noqa: E402
from protocol import ChatStream  # noqa: E402
import ports  # noqa: E402
import client  # noqa: E402

GAME = b'fswps2pal'
MAGIC = b'\xfd\xfc\x1e\x66\x6a\xb2'
failures = []


def check(ok, what):
    print(('ok   ' if ok else 'FAIL ') + what, flush=True)
    if not ok:
        failures.append(what)


def create_clear(ip, nick, password='secret-1'):
    """The original registration request (clear text)."""
    with socket.create_connection((ip, ports.port('account')), 5) as sock:
        sock.sendall(f'\\newuser\\\\nick\\{nick}\\email\\{nick}@ps2.fsw.com\\pass\\{password}\\productID\\1'
                     f'\\namespaceid\\0\\uniquenick\\\\gamename\\fswps2pal\\final\\'.encode())
        reply = b''
        while not reply.endswith(b'\\final\\'):
            chunk = sock.recv(256)
            if not chunk:
                break
            reply += chunk
        return reply


class Chat:
    def __init__(self, ip):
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

    def read(self, timeout=5):
        self.sock.settimeout(timeout)
        while b'\r\n' not in self.buffer:
            chunk = self.sock.recv(4096)
            if not chunk:
                return None
            self.buffer += self.rx.apply(chunk)
        line, self.buffer = self.buffer.split(b'\r\n', 1)
        return line.decode()

    def login(self, nick, password):
        digest = hashlib.md5(password.encode()).hexdigest()
        self.send(f'LOGIN 0 * {digest} :{nick}@{nick}@ps2.fsw.com')
        return self.read()

    def close(self):
        self.sock.close()


def create(ip, nick, password='secret-1'):
    return client.call(ip, client.OP_CREATE, GAME, nick, password)


def login(ip, nick, password):
    return client.call(ip, client.OP_LOGIN, GAME, nick, password)


def closed(sock, timeout=3):
    sock.settimeout(timeout)
    try:
        while sock.recv(4096):
            pass
        return True
    except OSError:
        return True
    except socket.timeout:
        return False


def udp(ip, port, packet, timeout=0.5, source=None):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        if source:
            sock.bind((source, 0))
        sock.settimeout(timeout)
        sock.sendto(packet, (ip, port))
        try:
            return sock.recv(4096)
        except socket.timeout:
            return None


def healthy(ip):
    return subprocess.run([sys.executable, '-B', str(HERE / 'healthcheck.py'), '--quiet', ip]).returncode == 0


def relay_pair(ip):
    """Negotiate one NAT session (both sides from one address) and join the relay."""
    cookie = secrets.token_bytes(4)
    socks = {}
    for side in (0, 1):
        for kind in (0, 1, 2):
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            s.bind((ip_client, 0))
            s.settimeout(2)
            socks[side, kind] = s
            s.sendto(MAGIC + b'\x02\x00' + cookie + bytes([kind, side, 1]) + bytes(6) + GAME + b'\0', (ip, ports.port('natneg')))
    for s in socks.values():
        s.recv(64)  # INIT acks (and CONNECT on kind 1)
    ready = {}
    for side in (0, 1):
        socks[side, 0].sendto(MAGIC + bytes([2, 0x40]) + cookie + bytes([side, 0]) + secrets.token_bytes(32) + GAME + b'\0',
                              (ip, ports.port('natneg')))
    for side in (0, 1):
        while True:
            reply = socks[side, 0].recv(256)
            if reply[7] == 0x41:
                ready[side] = reply
                break
    return cookie, socks, ready


def frame(token, side, counter, key, payload):
    head = MAGIC + bytes([2, 0x44]) + token + bytes([side]) + struct.pack('!Q', counter)
    body = head + payload + bytes(16)
    return body + hmac.new(key, body, 'sha256').digest()[:16]


ip_client = '127.0.0.1'

with tempfile.TemporaryDirectory() as work:
    ip = '127.' + '.'.join(str(1 + secrets.randbelow(253)) for _ in range(3))
    ip_client = ip
    cfg = Path(work) / 'server.ini'
    configure(cfg, ip, internet=True, log=str(Path(work) / 'server.log'), web_bind=ip, web_port=ports.use_free(ip))
    text = cfg.read_text().replace('relay_rate=131072', 'relay_rate=20000\nlogin_failures=3\nchat_lines=5\n'
                                   'relay_sessions_per_ip=2\nhandshakes_per_ip=50').replace(
                                   'clients_per_ip=16', 'clients_per_ip=6').replace('allow=any', 'allow=any\npassword_cost=12')
    cfg.write_text(text)
    with subprocess.Popen([sys.executable, '-B', str(HERE / 'server.py'), str(cfg)], cwd=work,
                          stdout=subprocess.PIPE, text=True) as server:
        try:
            check(server.stdout.readline().strip() == 'WarriorSpy ready', 'server starts in internet mode')
            # Clear-text passwords are refused on the internet.
            check(create_clear(ip, 'clear') == b'\\nur\\516\\final\\', 'clear-text registration refused')
            # Accounts: three per address per hour.
            replies = [create(ip, f'user{i}') for i in range(4)]
            check(all(r[0] == 0 and int(r[1][0]) > 0 for r in replies[:3]) and replies[3] == (4, []),
                  'fourth account from one address in an hour refused')
            check(create(ip, 'bad nick') == (1, []) and create(ip, 'x' * 31) == (1, []), 'invalid nicknames rejected')
            chat = Chat(ip)
            check(' 464 ' in (chat.login('user0', 'secret-1') or ''), 'clear-text Peer login refused')
            chat.close()
            # Logins: three failures lock the address out, even with the right password.
            results = [login(ip, 'user0', password)[0] for password in ('wrong', 'wrong', 'wrong', 'secret-1')]
            check(results == [2, 2, 2, 4], 'login lockout after three failures')
            # Chat flood: more than the line budget closes the connection.
            chat = Chat(ip)
            for _ in range(40):
                chat.send('USRIP')
            check(closed(chat.sock), 'chat line flood disconnected')
            # Connections per address.
            held = [socket.create_connection((ip, ports.port('list')), 5) for _ in range(6)]
            extra = socket.create_connection((ip, ports.port('list')), 5)
            check(closed(extra), 'seventh connection from one address closed')
            for sock in held + [extra]:
                sock.close()
            time.sleep(0.2)
            # Malformed input on every service; the server keeps answering.
            for _ in range(200):
                junk = secrets.token_bytes(secrets.randbelow(600))
                for port in (ports.port('master'), ports.port('natneg')):
                    udp(ip, port, junk, timeout=0.001)
                udp(ip, ports.port('natneg'), MAGIC + b'\x02' + bytes([0x40 + secrets.randbelow(6)]) + junk[:80],
                    timeout=0.001)
                udp(ip, ports.port('master'), b'\x03' + junk[:4] + b'gamename\0fswps2pal\0' + junk, timeout=0.001)
            account, chat, listing = ports.port('account'), ports.port('chat'), ports.port('list')
            for port, data in ((account, b'\\newuser\\' + b'\\x' * 5000), (account, b'WSA1' + bytes(32)),
                               (account, b'WSA1' + secrets.token_bytes(5000)), (chat, b'CRYPT des 1 nope\r\n'),
                               (chat, secrets.token_bytes(5000)), (listing, b'\xff\xff' + secrets.token_bytes(64)),
                               (listing, struct.pack('!H', 40) + b'\0\1\3' + secrets.token_bytes(35))):
                with socket.create_connection((ip, port), 5) as sock:
                    try:
                        sock.sendall(data)
                    except OSError:
                        pass
                    check(closed(sock), f'malformed request on TCP {port} closed')
            time.sleep(1.5)  # the UDP budget of this address refills
            check(healthy(ip), 'all services answer after malformed input')

            # Relay: authentication, replay window, bandwidth cap.
            cookie, socks, ready = relay_pair(ip)
            token = ready[0][13:21]
            keys = [ready[0][21:53], ready[1][21:53]]
            check(ready[0][13:21] == ready[1][13:21], 'both sides get one relay session token')
            host, guest = socks[1, 0], socks[0, 0]
            host.sendto(frame(token, 1, 1, keys[1], b'hello'), (ip, ports.port('natneg')))
            got = guest.recv(2048)
            check(got[25:30] == b'hello', 'authenticated frame forwarded')
            host.sendto(frame(token, 1, 1, keys[1], b'again'), (ip, ports.port('natneg')))
            host.sendto(frame(token, 1, 2, keys[0], b'wrong key'), (ip, ports.port('natneg')))
            damaged = bytearray(frame(token, 1, 3, keys[1], b'x'))
            damaged[-1] ^= 1  # The original byte may already be zero.
            host.sendto(damaged, (ip, ports.port('natneg')))
            host.sendto(frame(secrets.token_bytes(8), 1, 4, keys[1], b'no session'), (ip, ports.port('natneg')))
            guest.settimeout(0.5)
            try:
                stray = guest.recv(2048)
            except socket.timeout:
                stray = None
            check(stray is None, 'replayed, wrong-key, damaged and unknown-session frames dropped')
            # 20000 B/s per side, 40000 burst: three seconds of 1 KiB frames.
            sent = 0
            for counter in range(10, 130):
                host.sendto(frame(token, 1, counter, keys[1], bytes(1000)), (ip, ports.port('natneg')))
                sent += 1
                time.sleep(0.005)
            delivered = 0
            try:
                while True:
                    guest.recv(2048)
                    delivered += 1
            except socket.timeout:
                pass
            check(40 <= delivered < sent, f'relay bandwidth cap ({delivered} of {sent} 1 KiB frames passed)')
            # A request from another address for this session is ignored.
            other = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            other.bind(('127.0.0.2' if ip != '127.0.0.2' else '127.0.0.3', 0))
            other.settimeout(0.5)
            other.sendto(MAGIC + bytes([2, 0x40]) + cookie + bytes([1, 0]) + bytes(32) + GAME + b'\0', (ip, ports.port('natneg')))
            try:
                hijack = other.recv(256)
            except socket.timeout:
                hijack = None
            check(hijack is None, 'relay request from a foreign address ignored')
            # Session cap per address (2): a third pair is refused.
            relay_pair(ip)
            try:
                relay_pair(ip)
                third = True
            except socket.timeout:
                third = False
            check(not third, 'relay sessions per address capped')
            check(healthy(ip), 'all services answer at the end')
        finally:
            server.terminate()
            server.wait(timeout=5)
    log = (Path(work) / 'server.log').read_text()
    check('relay session limit' in log or 'session limit' in log, 'relay refusals logged')
    check(' closed (shutdown)' in log, 'relay traffic logged at shutdown')

print('FAILED: ' + '; '.join(failures) if failures else 'all server checks passed')
sys.exit(1 if failures else 0)
