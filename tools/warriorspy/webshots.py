#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Screenshots of every website page (desktop and phone widths): starts a
local server on a private loopback address with test accounts and drives a
headless Chrome over the DevTools protocol (a private profile in OUTDIR).

  webshots.py OUTDIR [--browser 'flatpak-spawn --host flatpak run com.google.Chrome']

The browser command must be able to write OUTDIR and reach the loopback
address (the Chrome Flatpak has the Documents folder and the host network)."""
import argparse
import base64
import json
from pathlib import Path
import secrets
import shlex
import socket
import struct
import subprocess
import sys
import tempfile
import time
import urllib.request

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from configure import configure  # noqa: E402
import client  # noqa: E402


class DevTools:
    """A minimal WebSocket client (RFC 6455) for one DevTools page target."""

    def __init__(self, url):
        rest = url.split('://', 1)[1]
        hostport, path = rest.split('/', 1)
        host, port = hostport.rsplit(':', 1)
        self.sock = socket.create_connection((host, int(port)), 30)
        key = base64.b64encode(secrets.token_bytes(16)).decode()
        self.sock.sendall((f'GET /{path} HTTP/1.1\r\nHost: {hostport}\r\nUpgrade: websocket\r\n'
                           f'Connection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n')
                          .encode())
        head = b''
        while b'\r\n\r\n' not in head:
            head += self.sock.recv(1)
        if b' 101 ' not in head.split(b'\r\n')[0]:
            raise RuntimeError(head.decode(errors='replace'))
        self.next = 0

    def _exactly(self, n):
        data = b''
        while len(data) < n:
            chunk = self.sock.recv(n - len(data))
            if not chunk:
                raise ConnectionError('DevTools closed')
            data += chunk
        return data

    def _send(self, text):
        payload, mask = text.encode(), secrets.token_bytes(4)
        n = len(payload)
        head = bytes([0x81]) + (bytes([0x80 | n]) if n < 126 else
                                bytes([0x80 | 126]) + struct.pack('!H', n) if n < 65536 else
                                bytes([0x80 | 127]) + struct.pack('!Q', n))
        self.sock.sendall(head + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(payload)))

    def _receive(self):
        message = b''
        while True:
            a, b = self._exactly(2)
            n = b & 0x7f
            if n == 126:
                n, = struct.unpack('!H', self._exactly(2))
            elif n == 127:
                n, = struct.unpack('!Q', self._exactly(8))
            message += self._exactly(n)
            if a & 0x80:
                return json.loads(message)

    def call(self, method, **params):
        self.next += 1
        self._send(json.dumps({'id': self.next, 'method': method, 'params': params}))
        while True:
            reply = self._receive()
            if reply.get('id') == self.next:
                if 'error' in reply:
                    raise RuntimeError(f'{method}: {reply["error"]}')
                return reply.get('result', {})

    def evaluate(self, script):
        result = self.call('Runtime.evaluate', expression=script, awaitPromise=True, returnByValue=True)
        if 'exceptionDetails' in result:
            raise RuntimeError(f'{script}: {result["exceptionDetails"]}')
        return result

    def open(self, url):
        self.call('Page.navigate', url=url)
        self.settle()

    def settle(self):
        for _ in range(100):
            time.sleep(0.1)
            state = self.evaluate('document.readyState').get('result', {}).get('value')
            if state == 'complete':
                break
        time.sleep(0.3)

    def shot(self, path, width, height=900, mobile=False):
        self.call('Emulation.setDeviceMetricsOverride', width=width, height=height,
                  deviceScaleFactor=2 if mobile else 1, mobile=mobile)
        time.sleep(0.3)
        full = self.evaluate('document.documentElement.scrollHeight')['result']['value']
        self.call('Emulation.setDeviceMetricsOverride', width=width, height=max(height, full),
                  deviceScaleFactor=2 if mobile else 1, mobile=mobile)
        time.sleep(0.3)
        data = self.call('Page.captureScreenshot', format='png', captureBeyondViewport=True)['data']
        path.write_bytes(base64.b64decode(data))
        print('wrote', path)

    def submit(self, form_action, values, form=None):
        fill = ';'.join(f'f.querySelector({json.dumps("[name=" + k + "]")}).value = {json.dumps(v)}'
                        for k, v in values.items())
        self.evaluate('window.__before = 1')
        find = form or f'form[action="{form_action}"]'
        self.evaluate(f'(() => {{ const f = document.querySelector({json.dumps(find)}); {fill};'
                      ' f.requestSubmit(); })()')
        for _ in range(100):  # wait for the next document
            time.sleep(0.1)
            if self.evaluate('window.__before === undefined && document.readyState === "complete"'
                             ).get('result', {}).get('value'):
                break
        time.sleep(0.3)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('outdir', type=Path)
    parser.add_argument('--browser', default='flatpak-spawn --host flatpak run com.google.Chrome')
    args = parser.parse_args()
    out = args.outdir.resolve()
    out.mkdir(parents=True, exist_ok=True)
    profile = out / 'chrome-profile'
    with tempfile.TemporaryDirectory() as work:
        ip = '127.' + '.'.join(str(1 + secrets.randbelow(253)) for _ in range(3))
        cfg = Path(work) / 'server.ini'
        configure(cfg, ip)
        cfg.write_text(cfg.read_text().replace('key=account.key', 'key=account.key\npassword_cost=12'))
        server = subprocess.Popen([sys.executable, '-B', str(HERE / 'server.py'), str(cfg)], cwd=work,
                                  stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        port = 9200 + secrets.randbelow(500)
        browser = None
        try:
            assert server.stdout.readline().strip() == 'WarriorSpy ready'
            for nick, password in (('FRIDI', 'SQUAD2026'), ('BRAVO', 'BRAVOPW1')):
                assert client.call(ip, client.OP_CREATE, b'fswps2pal', nick, password)[0] == 0
            # FRIDI is an admin (admin.py grant), BRAVO a player for the account page.
            subprocess.run([sys.executable, '-B', str(HERE / 'admin.py'), str(cfg), 'grant', 'FRIDI'], check=True,
                           stdout=subprocess.DEVNULL)
            site = f'http://{ip}:8090'
            browser = subprocess.Popen(shlex.split(args.browser) + [
                '--headless=new', '--no-first-run', '--no-default-browser-check', '--hide-scrollbars',
                '--disable-extensions', '--disable-sync', '--disable-background-networking',
                f'--user-data-dir={profile}', f'--disk-cache-dir={profile / "cache"}',
                f'--remote-debugging-port={port}', 'about:blank'],
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            for _ in range(100):
                try:
                    with urllib.request.urlopen(f'http://127.0.0.1:{port}/json/list', timeout=1) as reply:
                        targets = [t for t in json.load(reply) if t['type'] == 'page']
                    if targets:
                        break
                except OSError:
                    pass
                time.sleep(0.2)
            tools = DevTools(targets[0]['webSocketDebuggerUrl'])
            tools.call('Page.enable')
            login = {'nick': 'fridi', 'password': 'squad2026'}  # typed in lower case on purpose
            for width, mobile, tag in ((1280, False, 'desktop'), (390, True, 'phone')):
                tools.call('Network.enable')
                tools.call('Network.clearBrowserCookies')
                tools.open(site + '/')
                tools.shot(out / f'web-home-{tag}.png', width, mobile=mobile)
                tools.open(site + '/login')
                tools.shot(out / f'web-login-{tag}.png', width, mobile=mobile)
                tools.submit('/login', {'nick': 'FRIDI', 'password': 'WRONG'})
                tools.shot(out / f'web-login-error-{tag}.png', width, mobile=mobile)
                tools.submit('/login', login)
                tools.shot(out / f'web-account-{tag}.png', width, mobile=mobile)
                if tag == 'desktop':
                    tools.submit('/account/name', {'nick': 'BRAVO', 'password': 'SQUAD2026'})
                    tools.shot(out / 'web-rename-taken-desktop.png', width)
                    tools.submit('/account/name', {'nick': 'Fridi', 'password': 'SQUAD2026'})
                    tools.shot(out / 'web-renamed-desktop.png', width)
                    tools.submit('/account/password', {'current': 'SQUAD2026', 'new': 'PASSWORD',
                                                       'confirm': 'PASSWORD'})
                    tools.shot(out / 'web-password-rule-desktop.png', width)
                    tools.submit('/account/password', {'current': 'SQUAD2026', 'new': 'HAMMER2005',
                                                       'confirm': 'HAMMER2005'})
                    tools.shot(out / 'web-password-changed-desktop.png', width)
                    login = {'nick': 'Fridi', 'password': 'HAMMER2005'}
                # The admin panel (FRIDI has the admin flag).
                tools.open(site + '/admin')
                if tag == 'desktop':
                    tools.submit('/admin/news', {'news': 'Server maintenance Friday 20:00 UTC - see the website'})
                tools.shot(out / f'web-admin-{tag}.png', width, mobile=mobile)
                tools.open(site + '/admin/accounts')
                tools.shot(out / f'web-admin-accounts-{tag}.png', width, mobile=mobile)
                tools.open(site + '/admin/account?id=2')
                tools.shot(out / f'web-admin-account-{tag}.png', width, mobile=mobile)
                if tag == 'desktop':
                    tools.submit('/admin/account', {'nick': 'FRIDI'}, 'form:has(#nick)')  # rename: taken
                    tools.shot(out / 'web-admin-rename-taken-desktop.png', width)
                    tools.open(site + '/admin/account?id=1')
                    tools.shot(out / 'web-admin-own-account-desktop.png', width)
                tools.open(site + '/admin/log')
                tools.shot(out / f'web-admin-log-{tag}.png', width, mobile=mobile)
                tools.submit('/logout', {})
                tools.shot(out / f'web-signed-out-{tag}.png', width, mobile=mobile)
                tools.open(site + '/nothing')
                tools.shot(out / f'web-404-{tag}.png', width, mobile=mobile)
            tools.sock.close()
            with urllib.request.urlopen(f'http://127.0.0.1:{port}/json/version', timeout=5) as reply:
                DevTools(json.load(reply)['webSocketDebuggerUrl']).call('Browser.close')
        finally:
            if browser:
                browser.terminate()
                try:
                    browser.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    browser.kill()
            server.terminate()
            server.wait(timeout=5)


if __name__ == '__main__':
    main()
