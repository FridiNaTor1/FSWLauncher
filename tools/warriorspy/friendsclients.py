#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Two game clients (fsw/tests/friends_client.cpp), each with its own HOME and
known-servers file, against a local WarriorSpy server: a friend request,
accept, presence (a mission), a private room, a game invite, the accepted
invite's token and the join into the room with it. Used by ctest
(warriorspy_friends_clients).

  friendsclients.py <friends_client binary>"""
import os
import queue
import re
import secrets
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from configure import configure, TITLE_KEY  # noqa: E402
import ports  # noqa: E402

ONLINE, PLAYING, JOINABLE = 0x1, 0x2, 0x10
RECEIVEDINVITE, SENTREQUEST, RECEIVEDREQUEST = 0x8000000, 0x40000000, 0x80000000
failures = []


def check(ok, what):
    print(('ok   ' if ok else 'FAIL ') + what, flush=True)
    if not ok:
        failures.append(what)


class Client:
    def __init__(self, binary, ip, work, nick):
        home = work / ('home-' + nick.lower())
        for sub in ('config', 'data', 'cache', 'state', 'run'):
            (home / sub).mkdir(parents=True)
        env = dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(home / 'config'),
                   XDG_DATA_HOME=str(home / 'data'), XDG_CACHE_HOME=str(home / 'cache'),
                   XDG_STATE_HOME=str(home / 'state'), XDG_RUNTIME_DIR=str(home / 'run'))
        self.nick = nick
        self.proc = subprocess.Popen([binary, ip, TITLE_KEY, '--known', str(home / 'known'), '--create',
                                      nick, 'pw' + nick.lower()[:6]],
                                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, env=env)
        self.lines = queue.Queue()
        self.list = {}
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.proc.stdout:
            self.lines.put(line.rstrip('\n'))
        self.lines.put(None)

    def send(self, line):
        self.proc.stdin.write(line + '\n')
        self.proc.stdin.flush()

    def expect(self, pattern, seconds=10, condition=None):
        """The next line matching `pattern` (and `condition` on the list for "list" lines)."""
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            try:
                line = self.lines.get(timeout=max(0.01, deadline - time.monotonic()))
            except queue.Empty:
                break
            if line is None:
                break
            print(f'  {self.nick}: {line}', flush=True)
            if line.startswith('list'):
                self.list = {}
                for item in line.split()[1:]:
                    i, name, flags, activity, crc = item.split(':')
                    self.list[name] = (int(i), int(flags, 16), int(activity), int(crc))
            match = re.match(pattern, line)
            if match and (condition is None or condition(self.list)):
                return match
        return None

    def close(self):
        if self.proc.poll() is None:
            try:
                self.send('quit')
                self.proc.wait(timeout=5)
            except Exception:
                self.proc.kill()
                self.proc.wait()


def main():
    binary = sys.argv[1]
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        ip = '127.' + '.'.join(str(1 + secrets.randbelow(253)) for _ in range(3))
        cfg = work / 'local.ini'
        ports.use_free(ip)
        configure(cfg, ip, web_port=0)
        with open(work / 'server.log', 'w') as log, \
                subprocess.Popen([sys.executable, '-B', str(HERE / 'server.py'), str(cfg)], cwd=work,
                                 stdout=subprocess.PIPE, stderr=log, text=True) as server:
            clients = []
            try:
                if server.stdout.readline().strip() != 'WarriorSpy ready':
                    raise RuntimeError('Server failed to start')
                alice = Client(binary, ip, work, 'ALICE')
                clients.append(alice)
                a = alice.expect(r'signed-in (\d+) (\S+)')
                bob = Client(binary, ip, work, 'BOB')
                clients.append(bob)
                b = bob.expect(r'signed-in (\d+) (\S+)')
                check(a and b, 'both clients registered and signed in (separate HOMEs)')
                if not (a and b):
                    return
                alice_id, alice_nick = int(a[1]), a[2]
                bob_id, bob_nick = int(b[1]), b[2]

                alice.send(f'send FRIEND ADD {bob_nick}')
                check(alice.expect(rf'reply ADD 0 {bob_id}'), 'request accepted by the server')
                check(alice.expect(r'list', condition=lambda l: bob_nick in l and l[bob_nick][1] & SENTREQUEST)
                      or (bob_nick in alice.list and alice.list[bob_nick][1] & SENTREQUEST), 'sender sees Sent Request')
                check(bob.expect(r'list', condition=lambda l: alice_nick in l and l[alice_nick][1] & RECEIVEDREQUEST),
                      'receiver sees Received Request')

                bob.send(f'send FRIEND ACCEPT {alice_id}')
                check(bob.expect(r'list', condition=lambda l: alice_nick in l and l[alice_nick][1] & ONLINE and
                                 not l[alice_nick][1] & (SENTREQUEST | RECEIVEDREQUEST)), 'accepted: friend online')
                check(alice.expect(r'list', condition=lambda l: bob_nick in l and l[bob_nick][1] & ONLINE and
                                   not l[bob_nick][1] & SENTREQUEST), 'sender sees the friend online')

                alice.send('host -123,0,1,0,alice pwroom')
                check(alice.expect(r'hosting'), 'host: private room')
                check(bob.expect(r'list', condition=lambda l: l[alice_nick][2] == 2 and
                                 not l[alice_nick][1] & JOINABLE), 'presence: friend in a private room (not joinable)')
                # The room's mission running (the client stays in its room during a co-op mission).
                alice.send('presence 1 -123')
                check(bob.expect(r'list', condition=lambda l: l[alice_nick][1] & PLAYING and
                                 l[alice_nick][2] == 3 and l[alice_nick][3] == -123),
                      'presence: friend in a mission (activity 3, mission CRC)')
                alice.send('presence 0 -123')
                check(bob.expect(r'list', condition=lambda l: not l[alice_nick][1] & PLAYING and
                                 l[alice_nick][2] == 2), 'presence: mission over, back in the room')
                alice.send(f'send INVITE {bob_id}')
                check(alice.expect(rf'reply INVITE 0 {bob_id}'), 'invite sent')
                check(bob.expect(r'list', condition=lambda l: l[alice_nick][1] & RECEIVEDINVITE and
                                 l[alice_nick][1] & JOINABLE), 'invitee sees the game invite (joinable)')
                bob.send(f'send ANSWER {alice_id} 1')
                t = bob.expect(rf'ticket {alice_id} (\S+) (~[0-9a-f]{{24}})')
                check(t and t[1] == alice_nick, 'accepted invite: a join token for the friend\'s room')
                if t:
                    bob.send(f'join {t[1]} ~000000000000000000000000')
                    check(bob.expect(r'error'), 'a wrong token cannot enter the private room')
                    bob.send(f'join {t[1]} {t[2]}')
                    check(bob.expect(r'joined (.*)', 15) is not None, 'joined the private room with the token')
                    check(alice.expect(rf'players .*{bob_nick}', 10), 'host sees the friend in the room')
            finally:
                for c in clients:
                    c.close()
                server.terminate()
                server.wait(timeout=5)
    if failures:
        print(f'{len(failures)} friends client check(s) failed')
        sys.exit(1)
    print('friends clients: all checks passed')


if __name__ == '__main__':
    main()
