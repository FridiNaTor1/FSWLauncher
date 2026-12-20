#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Co-op link tests between two real players (fsw coop_link_tests).

  nattest.py --loopback BINARY [--seconds N]
      Server and both players on a private loopback address, punching
      skipped: the whole session crosses the encrypted relay. Used by ctest.

  nattest.py --netns BINARY [--seconds N] [--only NAME] [--runtime-root DIR]
      On a Linux host with unprivileged user namespaces, ip and nft: builds
      an emulated internet (server on 203.0.113.1) and, per scenario, two
      home networks (both 192.168.1.0/24) behind full-cone, port-restricted,
      symmetric, carrier-grade or UPnP routers made with nftables. Checks
      that each pair connects directly where possible and through the relay
      otherwise, and prints the relay's per-session traffic. --runtime-root
      runs a binary built in a Flatpak SDK with that runtime's loader.
      Nothing leaves the namespaces.
"""
import argparse
import os
from pathlib import Path
import re
import secrets
import socket
import subprocess
import sys
import tempfile
import threading
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from configure import configure, TITLE_KEY  # noqa: E402
import ports  # noqa: E402

SERVER_IP = '203.0.113.1'

# name: (host side, guest side, expected host route, expected guest route)
# A side is a list of NAT layers from the player outwards.
SCENARIOS = {
    'full-full': (['full'], ['full'], 'Direct', 'Direct'),
    'full-restricted': (['full'], ['restricted'], 'Direct', 'Direct'),
    'restricted-restricted': (['restricted'], ['restricted'], 'Direct', 'Direct'),
    'full-symmetric': (['full'], ['symmetric'], 'Direct', 'Direct'),
    'restricted-symmetric': (['restricted'], ['symmetric'], 'Relay', 'Relay'),
    'symmetric-symmetric': (['symmetric'], ['symmetric'], 'Relay', 'Relay'),
    'cgnat-restricted': (['restricted', 'symmetric'], ['restricted'], 'Relay', 'Relay'),
    'upnp-restricted': (['upnp'], ['restricted'], 'UPnP', 'Direct'),
    'upnp-cgnat': (['upnp'], ['restricted', 'symmetric'], 'UPnP', 'Direct'),
}


def relay_lines(text):
    return [line for line in text.splitlines() if re.search(r' relay [0-9a-f]+ closed ', line)]


def start_server(cfg, work, prefix=()):
    log = open(Path(work) / 'server.log', 'a')
    child = subprocess.Popen([*prefix, sys.executable, '-B', str(HERE / 'server.py'), str(cfg)], cwd=work,
                             stdout=subprocess.PIPE, stderr=log, text=True)
    if child.stdout.readline().strip() != 'WarriorSpy ready':
        child.kill()
        raise RuntimeError('Server failed to start: ' + (Path(work) / 'server.log').read_text())
    return child


def stop(child):
    child.terminate()
    try:
        child.wait(timeout=5)
    except subprocess.TimeoutExpired:
        child.kill()


def players(host_cmd, guest_cmd, env_host, env_guest, timeout):
    procs = []
    for cmd, env in ((host_cmd, env_host), (guest_cmd, env_guest)):
        procs.append(subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=env))
        time.sleep(0.5)  # guest nicknames come from the millisecond clock
    outputs = []
    for proc in procs:
        try:
            out, _ = proc.communicate(timeout=timeout)
        except subprocess.TimeoutExpired:
            proc.kill()
            out, _ = proc.communicate()
            out += '\n(timed out)'
        outputs.append((proc.returncode, out))
    return outputs


def routes(output):
    found = re.search(r'^route (\w+)', output, re.M)
    return found.group(1) if found else None


def loopback(args):
    with tempfile.TemporaryDirectory() as work:
        ip = '127.' + '.'.join(str(1 + secrets.randbelow(253)) for _ in range(3))
        cfg = Path(work) / 'local.ini'
        configure(cfg, ip, web_port=ports.use_free(ip))
        server = start_server(cfg, work)
        try:
            env = dict(os.environ, FSW_WARRIORSPY_RELAY='1')
            cmd = [args.binary, ip, TITLE_KEY]
            results = players(cmd + ['host', str(args.seconds), 'Relay'], cmd + ['guest', str(args.seconds), 'Relay'],
                              env, env, args.seconds + 90)
        finally:
            stop(server)
        for code, out in results:
            print(out.strip())
        lines = relay_lines((Path(work) / 'server.log').read_text())
        print(*lines, sep='\n')
        return 0 if all(code == 0 for code, _ in results) and lines else 1


# --- network namespaces ---------------------------------------------------

def run(*cmd, input=None, check=True):
    return subprocess.run(cmd, input=input, text=True, capture_output=True, check=check)


class Namespace:
    """A network namespace held open by a sleeping child."""

    def __init__(self, name):
        self.name = name
        self.proc = subprocess.Popen(['unshare', '-n', 'sleep', 'infinity'], stdin=subprocess.DEVNULL,
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        LIVE.append(self)
        mine = os.readlink('/proc/self/ns/net')
        for _ in range(200):
            try:
                if os.readlink(f'/proc/{self.proc.pid}/ns/net') != mine:
                    break
            except FileNotFoundError:
                pass
            time.sleep(0.01)
        else:
            raise RuntimeError('namespace did not start')
        self.do('ip', 'link', 'set', 'lo', 'up')

    def prefix(self):
        return ['nsenter', '-t', str(self.proc.pid), '-n']

    def do(self, *cmd, input=None):
        result = run(*self.prefix(), *cmd, input=input, check=False)
        if result.returncode:
            raise RuntimeError(f'{self.name}: {" ".join(cmd)}: {result.stderr.strip()}')
        return result.stdout

    def close(self):
        if self in LIVE:
            LIVE.remove(self)
        self.proc.kill()
        self.proc.wait()


LIVE = []  # every namespace still held open, closed on any exit


def wire(outer, inner, outer_name, inner_name):
    """A veth pair from `outer` (None: this namespace) into `inner`."""
    prefix = outer.prefix() if outer else []
    moving = 'tmp' + secrets.token_hex(4)  # `inner_name` may exist in `outer` (a nested router's wan)
    run(*prefix, 'ip', 'link', 'add', outer_name, 'type', 'veth', 'peer', 'name', moving)
    run(*prefix, 'ip', 'link', 'set', moving, 'netns', str(inner.proc.pid))
    run(*prefix, 'ip', 'link', 'set', outer_name, 'up')
    inner.do('ip', 'link', 'set', moving, 'name', inner_name)
    inner.do('ip', 'link', 'set', inner_name, 'up')


NAT_RULES = {
    # Endpoint-independent mapping and filtering: anything reaches the player.
    'full': 'chain pre {{ type nat hook prerouting priority dstnat; iifname "wan" udp dport 1024-65535 dnat to {inside}; }}\n'
            'chain post {{ type nat hook postrouting priority srcnat; oifname "wan" masquerade persistent; }}',
    # Linux masquerade keeps the source port (endpoint-independent mapping)
    # and only lets replies in: a port-restricted cone.
    'restricted': 'chain post {{ type nat hook postrouting priority srcnat; oifname "wan" masquerade persistent; }}',
    # A new random port for every destination: punching cannot predict it.
    'symmetric': 'chain post {{ type nat hook postrouting priority srcnat; oifname "wan" masquerade fully-random; }}',
    # Symmetric, but its UPnP gateway (--igd) adds forwards to chain pre.
    'upnp': 'chain pre {{ type nat hook prerouting priority dstnat; }}\n'
            'chain post {{ type nat hook postrouting priority srcnat; oifname "wan" masquerade fully-random; }}',
}


# Like a home router's WAN zone: unsolicited packets to the router itself are
# dropped (and so never leave a conntrack entry that would block punching).
ROUTER_FIREWALL = ('table inet filter {\n'
                   'chain input { type filter hook input priority filter; iifname "wan" ct state new drop; }\n'
                   '}\n')


class Side:
    """A player behind one or more NAT routers, outermost on the internet bridge."""

    def __init__(self, tag, layers, public_ip, bridge):
        self.igd = None
        chain = list(reversed(layers))  # outermost first
        routers = [Namespace(f'{tag}-nat{depth}') for depth in range(len(chain))]
        self.player = Namespace(f'{tag}-player')
        self.namespaces = routers + [self.player]
        self.uplink = f'{tag}up'
        wire(None, routers[0], self.uplink, 'wan')
        run('ip', 'link', 'set', self.uplink, 'master', bridge)
        routers[0].do('ip', 'addr', 'add', f'{public_ip}/24', 'dev', 'wan')
        for depth, (router, kind) in enumerate(zip(routers, chain)):
            last = depth == len(chain) - 1
            net = '192.168.1' if last else f'100.64.{depth}'
            router.kind, router.lan_ip, router.inside = kind, f'{net}.1', f'{net}.2'
            inner = self.player if last else routers[depth + 1]
            port = 'eth0' if last else 'wan'
            wire(router, inner, 'lan', port)
            router.do('ip', 'addr', 'add', f'{router.lan_ip}/24', 'dev', 'lan')
            inner.do('ip', 'addr', 'add', f'{router.inside}/24', 'dev', port)
            inner.do('ip', 'route', 'add', 'default', 'via', router.lan_ip)
            router.do('sysctl', '-qw', 'net.ipv4.ip_forward=1')
            rules = NAT_RULES[kind].format(inside=router.inside)
            router.do('nft', '-f', '-', input=f'table ip nat {{\n{rules}\n}}\n' + ROUTER_FIREWALL)
        self.gateway = routers[-1]
        if self.gateway.kind == 'upnp':
            self.igd = subprocess.Popen([*self.gateway.prefix(), sys.executable, '-B', __file__, '--igd',
                                         self.gateway.lan_ip, self.gateway.inside],
                                        stdout=subprocess.PIPE, text=True)
            if self.igd.stdout.readline().strip() != 'igd ready':
                raise RuntimeError('UPnP gateway failed to start')

    def close(self):
        if self.igd:
            self.igd.kill()
            for line in self.igd.stdout.read().splitlines():
                print('    gateway:', line)  # mapped / removed port
            self.igd.wait()
        for ns in reversed(self.namespaces):
            ns.close()
        # The kernel tears a namespace down later; drop its uplink now so the
        # next scenario starts on a clean bridge and can reuse the name.
        run('ip', 'link', 'del', self.uplink, check=False)


def netns(args):
    if os.environ.get('NATTEST_INNER') != '1':
        env = dict(os.environ, NATTEST_INNER='1')
        os.execvpe('unshare', ['unshare', '-rn', '--', sys.executable, '-B', __file__, *sys.argv[1:]], env)
    run('ip', 'link', 'set', 'lo', 'up')
    run('ip', 'link', 'add', 'inet', 'type', 'bridge')
    run('ip', 'addr', 'add', f'{SERVER_IP}/24', 'dev', 'inet')
    run('ip', 'link', 'set', 'inet', 'up')
    binary = [args.binary]
    if args.runtime_root:
        root = args.runtime_root
        binary = [f'{root}/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2', '--library-path',
                  f'{root}/lib/x86_64-linux-gnu:{root}/lib', args.binary]
    failures = []
    with tempfile.TemporaryDirectory() as work:
        cfg = Path(work) / 'server.ini'
        configure(cfg, SERVER_IP, internet=True)
        server = start_server(cfg, work)
        try:
            names = [args.only] if args.only else list(SCENARIOS)
            for name in names:
                index = list(SCENARIOS).index(name)  # same addresses with --only
                host_layers, guest_layers, want_host, want_guest = SCENARIOS[name]
                host = Side('h', host_layers, f'203.0.113.{10 + 2 * index}', 'inet')
                guest = Side('g', guest_layers, f'203.0.113.{11 + 2 * index}', 'inet')
                try:
                    cmd = [*binary, SERVER_IP, TITLE_KEY]
                    env_host = dict(os.environ)
                    if host.igd:
                        env_host['FSW_UPNP_SSDP'] = f'{host.gateway.lan_ip}:1900'
                    started = time.monotonic()
                    results = players([*host.player.prefix(), *cmd, 'host', str(args.seconds), want_host],
                                      [*guest.player.prefix(), *cmd, 'guest', str(args.seconds), want_guest],
                                      env_host, dict(os.environ), args.seconds + 120)
                    got = [routes(out) for _, out in results]
                    ok = all(code == 0 for code, _ in results)
                    print(f'== {name}: host {got[0]} (want {want_host}), guest {got[1]} (want {want_guest}), '
                          f'{"passed" if ok else "FAILED"} in {time.monotonic() - started:.0f} s', flush=True)
                    for _, out in results:
                        for line in out.strip().splitlines():
                            print('   ', line)
                    if not ok:
                        failures.append(name)
                finally:
                    host.close()
                    guest.close()
        finally:
            stop(server)
        log = (Path(work) / 'server.log').read_text()
        print('== relay sessions')
        print(*relay_lines(log), sep='\n')
        print('== server warnings')
        print(*[line for line in log.splitlines() if ' WARNING ' in line or ' ERROR ' in line], sep='\n')
    print('FAILED: ' + ', '.join(failures) if failures else 'all scenarios passed')
    return 1 if failures else 0


# --- UPnP gateway double (runs inside a router namespace) -----------------

def igd(lan_ip, inside):
    """SSDP + a minimal WANIPConnection:1 that adds real nftables forwards."""
    from http.server import BaseHTTPRequestHandler, HTTPServer
    service = 'urn:schemas-upnp-org:service:WANIPConnection:1'
    description = (f'<?xml version="1.0"?><root><device><deviceType>urn:schemas-upnp-org:device:'
                   f'InternetGatewayDevice:1</deviceType><deviceList><device><serviceList><service>'
                   f'<serviceType>{service}</serviceType><controlURL>/ctl/IPConn</controlURL>'
                   f'</service></serviceList></device></deviceList></device></root>')
    mappings = {}

    def ssdp():
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        sock.bind((lan_ip, 1900))
        while True:
            data, addr = sock.recvfrom(2048)
            if data.startswith(b'M-SEARCH'):
                sock.sendto(f'HTTP/1.1 200 OK\r\nST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n'
                            f'LOCATION: http://{lan_ip}:5000/rootDesc.xml\r\n\r\n'.encode(), addr)

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def reply(self, code, body=b''):
            self.send_response(code)
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            self.reply(200 if self.path == '/rootDesc.xml' else 404, description.encode())

        def do_POST(self):
            body = self.rfile.read(int(self.headers['Content-Length'])).decode()
            action = self.headers.get('SOAPAction', '').strip('"').split('#')[-1]
            value = lambda tag: re.search(f'<{tag}>([^<]*)</{tag}>', body).group(1)  # noqa: E731
            port = int(value('NewExternalPort'))
            if action == 'GetSpecificPortMappingEntry':
                return self.reply(200 if port in mappings else 500)
            if action == 'AddPortMapping':
                if port in mappings or value('NewInternalClient') != inside or int(value('NewLeaseDuration')) == 0:
                    return self.reply(500)
                run('nft', 'add', 'rule', 'ip', 'nat', 'pre', 'iifname', '"wan"', 'udp', 'dport', str(port),
                    'dnat', 'to', f'{inside}:{value("NewInternalPort")}')
                mappings[port] = True
                print(f'mapped {port}', flush=True)
                return self.reply(200)
            if action == 'DeletePortMapping' and mappings.pop(port, None):
                print(f'removed {port}', flush=True)
                return self.reply(200)
            self.reply(500)

    threading.Thread(target=ssdp, daemon=True).start()
    server = HTTPServer((lan_ip, 5000), Handler)
    print('igd ready', flush=True)
    server.serve_forever()


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == '--igd':
        igd(sys.argv[2], sys.argv[3])
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--loopback', action='store_true')
    mode.add_argument('--netns', action='store_true')
    parser.add_argument('binary')
    parser.add_argument('--seconds', type=int, default=12)
    parser.add_argument('--only', choices=SCENARIOS)
    parser.add_argument('--runtime-root')
    args = parser.parse_args()
    try:
        sys.exit(loopback(args) if args.loopback else netns(args))
    finally:
        for ns in list(LIVE):
            ns.close()
