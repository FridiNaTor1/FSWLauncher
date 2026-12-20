#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check that every WarriorSpy service answers: availability (UDP 27900),
NAT negotiation (UDP 27901), Peer chat (TCP 6667), master list (TCP 28910),
the encrypted account channel (TCP 29901: a full handshake) and, with
--web, the account website. Exit status 0 when all answer.

  healthcheck.py [host] [--game fswps2pal] [--timeout 3] [--quiet] [--web http://127.0.0.1:8090/]
"""
import argparse
from pathlib import Path
import secrets
import socket
import sys
import urllib.request

sys.path.insert(0, str(Path(__file__).resolve().parent))
from client import Channel  # noqa: E402
import ports  # noqa: E402

MAGIC = b'\xfd\xfc\x1e\x66\x6a\xb2'


def udp(host, port, packet, timeout):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.settimeout(timeout)
        sock.connect((host, port))
        sock.send(packet)
        return sock.recv(2048)


def checks(host, game, timeout, web=''):
    p = ports.current()  # (the defaults; a test server's FSW_WARRIORSPY_PORTS)
    yield f'availability (UDP {p["master"]})', lambda: udp(host, p['master'], b'\x09\0\0\0\0' + game + b'\0', timeout) == \
        b'\xfe\xfd\x09\0\0\0\0'
    # An INIT for a random cookie: acknowledged, then forgotten after two minutes.
    cookie = secrets.token_bytes(4)
    init = MAGIC + b'\x02\x00' + cookie + b'\x02\x00\x01' + bytes(6) + game + b'\0'
    yield f'NAT negotiation (UDP {p["natneg"]})', lambda: udp(host, p['natneg'], init, timeout)[:12] == \
        MAGIC + b'\x02\x01' + cookie

    def chat():
        with socket.create_connection((host, p['chat']), timeout) as sock:
            sock.sendall(b'CRYPT des 1 ' + game + b'\r\n')
            reply = sock.recv(256)
            sock.sendall(b'QUIT :health\r\n')
            return reply.startswith(b':s 705 ')
    yield f'Peer chat (TCP {p["chat"]})', chat
    def master():
        with socket.create_connection((host, p['list']), timeout):
            return True
    yield f'master list (TCP {p["list"]})', master

    def accounts():
        Channel(host, timeout).close()
        return True
    yield f'account channel (TCP {p["account"]})', accounts
    if web:
        def website():
            with urllib.request.urlopen(web, timeout=timeout) as reply:
                return reply.status == 200 and b'WarriorSpy' in reply.read()
        yield f'website ({web})', website


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('host', nargs='?', default='127.0.0.1')
    parser.add_argument('--game', default='fswps2pal')
    parser.add_argument('--timeout', type=float, default=3)
    parser.add_argument('--quiet', action='store_true')
    parser.add_argument('--web', default='', help='the website\'s local address, e.g. http://127.0.0.1:8090/')
    args = parser.parse_args()
    failed = 0
    for name, check in checks(args.host, args.game.encode('ascii'), args.timeout, args.web):
        try:
            ok = check()
        except (OSError, ValueError):
            ok = False
        failed += not ok
        if not args.quiet or not ok:
            print(f'{"ok  " if ok else "FAIL"} {name}')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
