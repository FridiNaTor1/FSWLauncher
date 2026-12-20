#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""WarriorSpy: the PAL GameSpy services (account creation, Peer chat, QR2,
master list, NAT negotiation) plus an encrypted UDP relay for players whose
NATs cannot be punched, the encrypted account channel the native clients
use for registration and sign-in, the friends list with presence and game
invites (Peer commands, see Friends below), and the account website
(web.py). No upstream servers or DNS lookups of players.

Local mode (allow = local) accepts loopback and RFC 1918 clients only.
Internet mode (allow = any) accepts everyone and relies on the limits in
[limits]; see DEPLOY.md. Clear-text passwords (the original registration
request and Peer's password digest) are only accepted in local mode.

  server.py server.ini               run
  server.py --public-key server.ini  print the account key the clients pin"""
import asyncio
import collections
import configparser
import hashlib
import hmac
import ipaddress
import json
import logging
import logging.handlers
import os
from pathlib import Path
import re
import secrets
import signal
import socket
import sqlite3
import struct
import sys
import time
import zlib

from accounts import (Accounts, cloud_unpack, GAME_NICK, LEGACY, OK, BAD_REQUEST, DENIED, TAKEN, LIMITED, FULL,
                      DISABLED, TOO_LARGE, EMPTY, SUSPENDED, UPDATE_REQUIRED)
from protocol import ChatStream, encrypt_list, response
import ports
import seal
import versions
from web import Website

log = logging.getLogger('warriorspy')

NICK = GAME_NICK
NETWORKS = [ipaddress.ip_network(net) for net in
            ('127.0.0.0/8', '10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16')]
GAME = re.compile(rb'[a-z0-9_]{1,31}')
FIELD = re.compile(rb'[\x20-\x7e]{0,255}')

# Defaults for [limits]. Rates are per second unless named otherwise.
LIMITS = {
    'clients': 2048,             # simultaneous TCP connections, all services
    'clients_per_ip': 16,        # simultaneous TCP connections from one address
    'chat_lines': 20,            # Peer lines per connection (burst 2x)
    'login_failures': 10,        # failed logins per address per 10 minutes
    'account_failures': 20,      # failed logins per account per 10 minutes
    'accounts_per_hour': 3,      # new accounts per address
    'accounts_per_day': 10,      # new accounts per address
    'accounts_total': 100000,    # database size cap
    'password_checks': 4,        # concurrent scrypt checks
    'handshakes_per_ip': 2,      # encrypted account channel handshakes per address (burst 10)
    'web_requests': 5,           # website requests per address (burst 30)
    'rooms': 2048,               # staging rooms
    'hosts': 4096,               # QR2 listings
    'hosts_per_ip': 16,          # QR2 listings from one address
    'udp_packets_per_ip': 100,   # QR2 / NAT packets from one address
    'nat_sessions': 4096,
    'relay_sessions': 1024,
    'relay_sessions_per_ip': 8,
    'relay_rate': 131072,        # bytes per second per player (burst 2 s)
    'relay_packets': 400,        # datagrams per second per player
    'relay_total': 33554432,     # bytes per second for all relay sessions
    'relay_idle': 60,            # seconds without traffic before a session closes
    'relay_lifetime': 43200,     # seconds a session may last
    'friend_ops': 1,             # friend / invite commands per account (burst 10)
    'invite_seconds': 600,       # a game invite's lifetime
    'cloud_bytes': 16777216,     # cross-save: uncompressed profile bundle per account (DEPLOY.md: measured 7.9 MB)
    'cloud_total': 8589934592,   # cross-save: compressed bytes for all accounts together (8 GiB)
    'cloud_ops': 20,             # cross-save requests per account per hour
    'admin_ops': 2,              # admin panel actions per admin (burst 20)
}

# The newest log lines for the admin panel's summary (every handler's format).
RECENT = collections.deque(maxlen=2000)


class RecentLog(logging.Handler):
    def emit(self, record):
        try:
            RECENT.append((record.created, record.levelname, record.getMessage()))
        except Exception:
            self.handleError(record)


def code_version():
    """The release folder install.sh made (or 'source'), with the release version from a signed release's VERSION
    file (release.py), and a hash of the code."""
    here = Path(__file__).resolve().parent
    digest = hashlib.sha256()
    for name in sorted(p.name for p in here.glob('*.py')):
        digest.update(name.encode() + b'\0' + (here / name).read_bytes())
    release = here.name if here.parent.name == 'releases' else 'source'
    try:
        release += ' (' + versions.text(versions.parse(json.loads((here / 'VERSION').read_text())['version'])) + ')'
    except (OSError, ValueError, KeyError, TypeError):
        pass
    return release, digest.hexdigest()[:12]


class Limits:
    def __init__(self, section=None):
        for name, value in LIMITS.items():
            setattr(self, name, int(section.get(name, value)) if section is not None else value)


class Bucket:
    """Token bucket: `rate` per second with a burst of `burst`."""
    __slots__ = ('rate', 'burst', 'level', 'stamp')

    def __init__(self, rate, burst=None):
        self.rate, self.burst = rate, burst if burst is not None else rate
        self.level, self.stamp = self.burst, time.monotonic()

    def take(self, amount=1):
        now = time.monotonic()
        self.level = min(self.burst, self.level + (now - self.stamp) * self.rate)
        self.stamp = now
        if self.level < amount:
            return False
        self.level -= amount
        return True


class Window:
    """Events per key within a sliding period (failed logins, new accounts)."""

    def __init__(self, period):
        self.period, self.events = period, {}

    def count(self, key):
        cutoff = time.monotonic() - self.period
        times = [t for t in self.events.get(key, ()) if t > cutoff]
        if times:
            self.events[key] = times
        else:
            self.events.pop(key, None)
        return len(times)

    def add(self, key):
        self.count(key)
        self.events.setdefault(key, []).append(time.monotonic())
        if len(self.events) > 65536:
            for stale in list(self.events)[:16384]:
                self.events.pop(stale, None)


def local(ip):
    try:
        return any(ipaddress.ip_address(ip) in net for net in NETWORKS)
    except ValueError:
        return False


def private_lan(raw):
    """A reported LAN address: RFC 1918 only (loopback stays per machine)."""
    ip = ipaddress.ip_address(raw)
    return any(ip in net for net in NETWORKS[1:])


def fields(parts):
    return dict(zip(parts[::2], parts[1::2]))


def pack(value):
    return bytes([len(value)]) + value


def endpoint(addr):
    return socket.inet_aton(addr[0]) + struct.pack('!H', addr[1])


MAGIC = b'\xfd\xfc\x1e\x66\x6a\xb2'
RELAY_REQUEST, RELAY_READY, RELAY_OFFER, MAPPED_PORT, RELAY_DATA = 0x40, 0x41, 0x42, 0x43, 0x44
RELAY_HEADER, RELAY_TAG, RELAY_MAC, RELAY_LIMIT = 25, 16, 16, 1400


class UdpGate:
    """Per-address packet budget shared by the UDP services."""

    def __init__(self, allow_any, rate):
        self.allow_any, self.rate, self.buckets = allow_any, rate, {}

    def admit(self, ip, cost=1):
        if not self.allow_any and not local(ip):
            return False
        bucket = self.buckets.get(ip)
        if bucket is None:
            if len(self.buckets) > 65536:
                self.buckets.clear()
            bucket = self.buckets[ip] = Bucket(self.rate, self.rate * 2)
        return bucket.take(cost)


class NatSession:
    __slots__ = ('expires', 'clients', 'lan', 'mapped', 'requests', 'relay', 'offered', 'connected')

    def __init__(self, now):
        self.expires = now + 120
        self.clients = [{}, {}]      # per side: INIT kind -> address
        self.lan = [None, None]      # per side: reported LAN endpoint (kind 2)
        self.mapped = [None, None]   # per side: (public ip, UPnP port)
        self.requests = [None, None]  # per side: (X25519 key, address)
        self.relay = None
        self.offered = [0.0, 0.0]
        self.connected = False


class Relay:
    __slots__ = ('token', 'keys', 'pubs', 'addrs', 'highest', 'window', 'buckets', 'packets',
                 'bytes', 'frames', 'created', 'last', 'game', 'peak', 'second', 'second_bytes')

    def __init__(self, game, pubs, addrs, limits):
        self.token = secrets.token_bytes(8)
        self.keys = [secrets.token_bytes(32), secrets.token_bytes(32)]
        self.pubs, self.addrs, self.game = pubs, addrs, game
        self.highest, self.window = [0, 0], [0, 0]
        self.buckets = [Bucket(limits.relay_rate, limits.relay_rate * 2) for _ in range(2)]
        self.packets = [Bucket(limits.relay_packets, limits.relay_packets * 2) for _ in range(2)]
        self.bytes, self.frames = [0, 0], [0, 0]
        self.created = self.last = time.monotonic()
        self.peak = self.second_bytes = 0
        self.second = int(self.created)

    def fresh(self, side, counter):
        """Server-side replay window, so captured frames cannot be re-sent."""
        high = self.highest[side]
        if counter == 0 or (counter <= high and (high - counter >= 64 or (self.window[side] >> (high - counter)) & 1)):
            return False
        if counter > high:
            shift = counter - high
            self.window[side] = 1 if shift >= 64 else ((self.window[side] << shift) | 1) & (2**64 - 1)
            self.highest[side] = counter
        else:
            self.window[side] |= 1 << (high - counter)
        return True


class Negotiator(asyncio.DatagramProtocol):
    """NatNeg on UDP 27901 and the relay fallback on the same port."""

    def __init__(self, keys, gate, limits):
        self.keys, self.gate, self.limits = keys, gate, limits
        self.sessions = {}
        self.relays = {}
        self.total = Bucket(limits.relay_total, limits.relay_total)

    def connection_made(self, transport):
        self.transport = transport

    def expire(self, now):
        for pair in [p for p, s in self.sessions.items() if s.expires < now]:
            del self.sessions[pair]
        for token in [t for t, r in self.relays.items()
                      if now - r.last > self.limits.relay_idle or now - r.created > self.limits.relay_lifetime]:
            self.close(token, 'idle' if now - self.relays[token].last > self.limits.relay_idle else 'lifetime')

    def close(self, token, why):
        relay = self.relays.pop(token)
        seconds = max(time.monotonic() - relay.created, 1e-3)
        log.info('relay %s closed (%s): %.0f s, host %d B / %d frames, guest %d B / %d frames, '
                 'average %.1f kbit/s, peak %.1f kbit/s', token.hex(), why, seconds,
                 relay.bytes[1], relay.frames[1], relay.bytes[0], relay.frames[0],
                 sum(relay.bytes) * 8 / seconds / 1000, relay.peak * 8 / 1000)

    def stats(self):
        return len(self.sessions), len(self.relays)

    def datagram_received(self, packet, addr):
        try:
            self.receive(packet, addr)
        except (ValueError, IndexError, KeyError, struct.error, OSError):
            pass

    def receive(self, packet, addr):
        if len(packet) < 8 or packet[:6] != MAGIC or packet[6] != 2:
            return
        kind = packet[7]
        # Relay data is paid for by the session's own budget below.
        if not self.gate.admit(addr[0], 0.05 if kind == RELAY_DATA else 1):
            return
        now = time.monotonic()
        if kind == RELAY_DATA:
            return self.forward(packet, addr, now)
        self.expire(now)
        if kind == 0:
            self.init(packet, addr, now)
        elif kind == MAPPED_PORT:
            if not 18 <= len(packet) <= 50 or packet[-1] != 0 or packet[12] > 1:
                return
            game, side = packet[16:-1], packet[12]
            port, = struct.unpack('!H', packet[14:16])
            if game not in self.keys or not port:
                return
            session = self.session(game, packet[8:12], now)
            if session:
                session.mapped[side] = (addr[0], port)
        elif kind == RELAY_REQUEST:
            self.request(packet, addr, now)

    def session(self, game, cookie, now):
        pair = game, cookie
        if pair not in self.sessions and len(self.sessions) >= self.limits.nat_sessions:
            return None
        return self.sessions.setdefault(pair, NatSession(now))

    def init(self, packet, addr, now):
        if not 22 <= len(packet) <= 64:
            return
        game, cookie = packet[21:-1], packet[8:12]
        kind, side = packet[12:14]
        if game not in self.keys or kind > 2 or side > 1 or packet[-1] != 0:
            return
        session = self.session(game, cookie, now)
        if session is None:
            return
        clients = session.clients
        clients[side][kind] = addr
        if kind == 2 and packet[15:19] != b'\0\0\0\0':
            session.lan[side] = (socket.inet_ntoa(packet[15:19]), struct.unpack('!H', packet[19:21])[0])
        self.transport.sendto(MAGIC + b'\x02\x01' + packet[8:21], addr)
        if all(len(client) == 3 for client in clients):
            session.connected = True
            for i, client in enumerate(clients):
                msg = MAGIC + b'\x02\x05' + cookie + endpoint(self.partner(session, 1 - i, i)) + b'\0\0'
                self.transport.sendto(msg, client[1])

    def partner(self, session, side, viewer):
        """Where `viewer` should punch to reach `side`."""
        seen = session.clients[side][0]
        other = session.clients[viewer][0]
        lan = session.lan[side]
        # Behind one router: the LAN address avoids hairpin NAT.
        if seen[0] == other[0] and lan and private_lan(lan[0]) and lan[1]:
            return lan
        mapped = session.mapped[side]
        if mapped and mapped[0] == seen[0]:
            return mapped
        return seen

    def request(self, packet, addr, now):
        if not 47 <= len(packet) <= 80 or packet[-1] != 0 or packet[12] > 1 or packet[13] != 0:
            return
        game, cookie, side, pub = packet[46:-1], packet[8:12], packet[12], packet[14:46]
        session = self.sessions.get((game, cookie))
        if session is None or not session.connected:
            return
        # Only the gameplay socket that negotiated this side may join.
        if session.clients[side].get(0, ('',))[0] != addr[0]:
            return
        relay = session.relay
        if relay is None:
            session.requests[side] = (pub, addr)
            if session.requests[1 - side] is None:
                other = session.clients[1 - side].get(0)
                if other and now - session.offered[1 - side] >= 0.5:
                    session.offered[1 - side] = now
                    self.transport.sendto(MAGIC + bytes([2, RELAY_OFFER]) + cookie + bytes([1 - side]), other)
                return
            if len(self.relays) >= self.limits.relay_sessions or any(
                    self.per_ip(ip) >= self.limits.relay_sessions_per_ip
                    for ip in {session.requests[0][1][0], session.requests[1][1][0]}):
                log.warning('relay refused for %s: session limit', addr[0])
                return
            pubs = [session.requests[0][0], session.requests[1][0]]
            relay = session.relay = Relay(game, pubs, [session.requests[0][1], session.requests[1][1]], self.limits)
            while relay.token in self.relays:
                relay.token = secrets.token_bytes(8)
            self.relays[relay.token] = relay
            session.expires = now + 120
            log.info('relay %s opened for %s:%d and %s:%d', relay.token.hex(), *relay.addrs[1], *relay.addrs[0])
            for s in (0, 1):
                self.ready(relay, cookie, s)
        elif relay.token in self.relays and relay.pubs[side] == pub:
            relay.addrs[side] = addr
            self.ready(relay, cookie, side)

    def ready(self, relay, cookie, side):
        self.transport.sendto(MAGIC + bytes([2, RELAY_READY]) + cookie + bytes([side]) + relay.token +
                              relay.keys[side] + relay.pubs[1 - side], relay.addrs[side])

    def per_ip(self, ip):
        return sum(1 for r in self.relays.values() if r.addrs[0][0] == ip or r.addrs[1][0] == ip)

    def forward(self, packet, addr, now):
        size = len(packet)
        if not RELAY_HEADER + RELAY_TAG + RELAY_MAC <= size <= RELAY_HEADER + RELAY_LIMIT + RELAY_TAG + RELAY_MAC:
            return
        relay = self.relays.get(packet[8:16])
        side = packet[16]
        if relay is None or side > 1:
            return
        mac = hmac.new(relay.keys[side], packet[:-RELAY_MAC], 'sha256').digest()[:RELAY_MAC]
        if not hmac.compare_digest(mac, packet[-RELAY_MAC:]):
            return
        if not relay.fresh(side, int.from_bytes(packet[17:25], 'big')):
            return
        if not relay.packets[side].take() or not relay.buckets[side].take(size) or not self.total.take(size):
            return
        # A valid frame proves the sender: follow its NAT if the port moved.
        relay.addrs[side] = addr
        relay.last = now
        relay.bytes[side] += size
        relay.frames[side] += 1
        second = int(now)
        if second != relay.second:
            relay.second, relay.second_bytes = second, 0
        relay.second_bytes += size
        relay.peak = max(relay.peak, relay.second_bytes)
        self.transport.sendto(packet, relay.addrs[1 - side])


class Directory(asyncio.DatagramProtocol):
    def __init__(self, keys, gate, limits):
        self.keys, self.gate, self.limits = keys, gate, limits
        self.pending = {}
        self.hosts = {}

    def connection_made(self, transport):
        self.transport = transport

    def expire(self):
        now = time.monotonic()
        for table in (self.pending, self.hosts):
            for addr in [a for a, v in table.items() if v[0] < now]:
                del table[addr]

    def datagram_received(self, packet, addr):
        if len(packet) < 5 or len(packet) > 2048 or not self.gate.admit(addr[0]):
            return
        try:
            self.receive(packet, addr)
        except (ValueError, IndexError, KeyError, OSError):
            pass

    def receive(self, packet, addr):
        self.expire()
        kind, token, payload = packet[0], packet[1:5], packet[5:]
        if kind == 9:
            status = int(payload[:-1] not in self.keys)
            self.transport.sendto(b'\xfe\xfd\x09' + struct.pack('!I', status), addr)
        elif kind == 3:
            parts = payload.split(b'\0')
            if len(parts) > 80 or not all(FIELD.fullmatch(p) for p in parts):
                return
            info = fields(parts)
            game = info.get(b'gamename')
            if game not in self.keys:
                return
            # A NAT that rebinds the reporting port (symmetric, or a mapping
            # that timed out during a game) moves the host to a new source
            # port; its instance key says it is the same host, so drop the
            # listing at the old port instead of keeping a ghost for 90 s.
            for table in (self.pending, self.hosts):
                for old in [a for a, v in table.items() if a != addr and a[0] == addr[0] and v[1] == token]:
                    del table[old]
            if info.get(b'statechanged') == b'2':
                self.pending.pop(addr, None)
                self.hosts.pop(addr, None)
                return
            if addr not in self.hosts and addr not in self.pending:
                if len(self.pending) >= 1024 or len(self.hosts) >= self.limits.hosts:
                    return
                if sum(1 for a in self.hosts if a[0] == addr[0]) >= self.limits.hosts_per_ip:
                    return
            challenge = secrets.token_hex(3).encode() + endpoint(addr).hex().upper().encode()
            self.pending[addr] = (time.monotonic()+30, token, info, response(challenge, self.keys[game]))
            self.transport.sendto(b'\xfe\xfd\x01' + token + challenge + b'\0', addr)
        elif kind == 1 and addr in self.pending:
            _, expected, info, answer = self.pending[addr]
            if token == expected and hmac.compare_digest(payload, answer + b'\0'):
                self.pending.pop(addr)
                self.hosts[addr] = (time.monotonic()+90, token, info)
                self.transport.sendto(b'\xfe\xfd\x0a' + token, addr)
        elif kind == 8 and addr in self.hosts and self.hosts[addr][1] == token:
            expires, token, info = self.hosts[addr]
            self.hosts[addr] = (max(expires, time.monotonic() + 90), token, info)

    @staticmethod
    def record(addr, info):
        """Flags and addresses of one listing: keys, a non-standard public
        port and, behind NAT, the reported LAN address and port."""
        flags, extra = 0x50, b''
        try:
            lan = socket.inet_aton(info.get(b'localip0', b'').decode('ascii'))
            port = int(info.get(b'localport', b'0'))
        except (OSError, ValueError, UnicodeError):
            lan, port = None, 0
        if lan and 0 < port < 65536 and (lan, port) != (socket.inet_aton(addr[0]), addr[1]):
            flags |= 0x02 | 0x20
            extra = lan + struct.pack('!H', port)
        return bytes([flags]) + endpoint(addr) + extra

    async def master(self, reader, writer):
        size, = struct.unpack('!H', await reader.readexactly(2))
        if not 19 <= size <= 1024:
            return
        data = await reader.readexactly(size-2)
        if data[:3] != b'\0\1\3':
            return
        game, source, rest = data[7:].split(b'\0', 2)
        if source != game or game not in self.keys:
            return
        seed = rest[:8]
        if len(seed) != 8:
            return
        _, keys, options = rest[8:].split(b'\0', 2)
        names = keys.strip(b'\\').split(b'\\')
        if len(names) > 32 or len(options) != 4 or not all(FIELD.fullmatch(n) and n for n in names):
            return
        out = bytearray(endpoint((writer.get_extra_info('peername')[0], 15151)))
        out.append(len(names))
        for key in names:
            out.extend(b'\0' + key + b'\0')
        out.append(0)
        self.expire()
        for addr, (_, _, info) in self.hosts.items():
            if info.get(b'gamename') != game or info.get(b'maxplayers') != b'2':
                continue
            out.extend(self.record(addr, info))
            for name in names:
                out.extend(b'\xff' + info.get(name, b'') + b'\0')
        out.extend(b'\0\xff\xff\xff\xff')
        salt = secrets.token_bytes(20)
        writer.write(bytes([0xec, 0xea ^ len(salt)]) + salt +
                     encrypt_list(seed, self.keys[game], salt, out))

        # Staging clients send the cookie on their existing master connection.
        await writer.drain()
        cookies = Bucket(2, 4)
        while True:
            msg = await asyncio.wait_for(reader.readexactly(19), 300)
            if msg[:3] != b'\0\x13\x02' or msg[9:15] != MAGIC or not cookies.take():
                return
            dst = socket.inet_ntoa(msg[3:7]), int.from_bytes(msg[7:9], 'big')
            self.expire()
            if dst in self.hosts:
                _, token, info = self.hosts[dst]
                if info.get(b'gamename') == game:
                    self.transport.sendto(b'\xfe\xfd\x06' + token + secrets.token_bytes(4) + msg[9:], dst)


# The encrypted account channel on TCP 29901 (fsw/network/account.cpp):
#   client: "WSA1", ephemeral X25519 key e (32)
#   server: static key S (32), ephemeral key E (32), confirmation tag (16)
#   th = SHA-256("WSA1" e S E); keys = HKDF-SHA256(X25519(E, e) X25519(S, e), salt th,
#   "WarriorSpy account v1", 64): client-to-server key, server-to-client key.
#   The tag seals an empty message with the server's key (nonce 0, data th):
#   only the holder of S can produce it, and the client checks S against the
#   key it pinned before it sends a password.
#   Then one request and one reply, each a record: length (2, big endian) and
#   ChaCha20-Poly1305 ciphertext (nonce: four zero bytes, 64-bit counter; the
#   client counts from 0, the server from 1).
# Request: operation (1) then fields (length byte, bytes): CREATE / LOGIN game,
# nick, password[, version, platform]. Reply: status (1) then fields: CREATE id; LOGIN id, nick, ticket; a request
# with the version adds the newest release when it is newer than the game's (else an empty field), or is refused
# with UPDATE_REQUIRED + latest, minimum (versions.py).
# The ticket (32 bytes, single use, 60 s) replaces the password digest in
# Peer's LOGIN on TCP 6667, so no password crosses the chat connection.
ACCOUNT_MAGIC = b'WSA1'
ACCOUNT_INFO = b'WarriorSpy account v1'
# OP_NEWS (fields: game[, version]): the reply is the status and the online menus'
# ticker text in UTF-8 (the rest of the record; empty: no ticker). The game
# asks when an online menu opens and every minute while one is shown. A game
# without the version check gets versions.OLD_CLIENT_NEWS while it may not sign in.
# With the version the reply starts with one field: the seconds until an
# announced restart (empty: none; versions.Restart, updater.py).
OP_CREATE, OP_LOGIN, OP_NEWS = 1, 2, 7  # 3..6: OP_CLOUD_* below
TICKET_SECONDS = 60
# Cross-save (schema 4): one profile bundle per account. Requests carry game, nick, password like LOGIN.
#   INFO                      reply OK, present (0/1), then the slot's fields
#   UPLOAD + size, sha256, platform, version, profile, saved   reply OK (send) or a refusal; the client then
#                             sends the bundle in records of at most CLOUD_CHUNK bytes; final reply OK + fields
#                             (TOO_LARGE over cloud_bytes, BAD_REQUEST on a size / checksum mismatch)
#   DOWNLOAD                  reply OK + fields, then the bundle in records (EMPTY: nothing stored)
#   DELETE                    reply OK / EMPTY
# Fields: size, sha256 (32 bytes), uploaded, platform, version, profile, saved. Stored zlib-compressed.
OP_CLOUD_INFO, OP_CLOUD_UPLOAD, OP_CLOUD_DOWNLOAD, OP_CLOUD_DELETE = 3, 4, 5, 6
CLOUD_OPS = (OP_CLOUD_INFO, OP_CLOUD_UPLOAD, OP_CLOUD_DOWNLOAD, OP_CLOUD_DELETE)
CLOUD_CHUNK = 60000


def record_nonce(counter):
    return bytes(4) + counter.to_bytes(8, 'big')


def load_key(path):
    """The server's static X25519 key, created on the first start."""
    path = Path(path)
    if not path.exists():
        secret = secrets.token_bytes(32)
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(fd, 'wb') as file:
            file.write(secret)
        log.info('created the account key %s', path)
    secret = path.read_bytes()
    if len(secret) != 32:
        raise ValueError(f'{path} is not a 32-byte X25519 key')
    return secret


# Friends (native addition). The PAL buddy wrappers (CLiveFriends 0x21e840..)
# never log in; the game's friends menus (CUIFriendsManager 0x1d89d8..) read
# Xbox friend entries: an id, a name and the XONLINE_FRIENDSTATE flags below.
# A signed-in Peer connection (not a guest) carries the list:
#   FRIENDS                              the list: 820 per entry, then 821
#   FRIEND ADD <nick> | ACCEPT|REJECT|BLOCK|REMOVE <id>
#   INVITE <id> | UNINVITE <id>          into the caller's staging room
#   ANSWER <id> 0|1                      a received invite; 1 also answers 823
#   PRESENCE <mission 0|1> <crc> <voice 0|1> <visible 0|1>
# Replies :s 822 <nick> <op> <status> <id> (FRIEND_* below). Entries
# :s 820 <nick> <id> <name> <flags> <activity> <crc>: activity 0 menus, 1 the
# title lobby, 2 a staging room, 3 a mission; crc the signed mission CRC
# the player reported. The server pushes the whole list again whenever an
# entry changes. Accepting an invite returns :s 823 <nick> <id> <host> ~<token>:
# JOIN <room> ~<token> admits the invitee even into a private room.
F_ONLINE, F_PLAYING, F_VOICE, F_JOINABLE = 0x1, 0x2, 0x8, 0x10
F_SENTINVITE, F_RECEIVEDINVITE, F_INVITEACCEPTED, F_INVITEREJECTED = 0x4000000, 0x8000000, 0x10000000, 0x20000000
F_SENTREQUEST, F_RECEIVEDREQUEST = 0x40000000, 0x80000000
FRIEND_OK, FRIEND_INVALID, FRIEND_DENIED, FRIEND_FULL, FRIEND_LIMITED = range(5)


class Presence:
    """A signed-in account's connection as its friends see it."""
    def __init__(self, send, nick, joined, lobby):
        self.send, self.nick, self.joined, self.lobby = send, nick, joined, lobby
        self.visible, self.mission, self.voice, self.crc = True, False, False, 0

    def staging(self):
        return next((room for room in self.joined if room != self.lobby), None)

    def activity(self):
        if self.staging():
            return 3 if self.mission else 2
        return 1 if self.lobby in self.joined else 0


class CloudChannel:
    """The rest of one account-channel connection: sealed records with a 2-byte length; the client's records
    count from 0 (the request was 0), the server's from 1."""
    def __init__(self, reader, writer, inbound, outbound):
        self.reader, self.writer, self.inbound, self.outbound = reader, writer, inbound, outbound
        self.received, self.sent = 1, 1

    async def send(self, plain):
        sealed = seal.seal(self.outbound, record_nonce(self.sent), plain)
        self.sent += 1
        self.writer.write(len(sealed).to_bytes(2, 'big') + sealed)
        await self.writer.drain()

    async def receive(self, limit, timeout=60):
        size = int.from_bytes(await asyncio.wait_for(self.reader.readexactly(2), timeout), 'big')
        if not 16 <= size <= limit + 16:
            return None
        plain = seal.open_sealed(self.inbound, record_nonce(self.received),
                                 await asyncio.wait_for(self.reader.readexactly(size), timeout))
        self.received += 1
        return plain


def request_fields(request):
    """(op, [fields]) or None when the lengths do not add up."""
    op, values, at = request[0], [], 1
    while at < len(request):
        size = request[at]
        values.append(request[at + 1:at + 1 + size])
        at += 1 + size
    return (op, values) if at == len(request) else None


class Service:
    def __init__(self, keys, accounts, limits, allow_any, secret, gate=None, restart=None):
        self.keys, self.limits, self.allow_any = keys, limits, allow_any
        self.secret, self.public = secret, seal.public_key(secret)
        self.gate = UdpGate(allow_any, limits.udp_packets_per_ip)
        self.directory = Directory(keys, self.gate, limits)
        self.negotiator = Negotiator(keys, self.gate, limits)
        self.rooms = {}
        self.departures = {}
        self.passwords = {}
        self.flags = {}
        self.online = set()
        self.connections = {}
        self.tickets = {}
        self.present = {}
        self.handshakes = {}
        # Reconnecting retains the account's burst. Players sharing an IP have separate limits.
        self.friend_ops = collections.defaultdict(lambda: Bucket(limits.friend_ops, limits.friend_ops * 10))
        self.failures = Window(600)
        self.account_failures = Window(600)
        self.created_hour = Window(3600)
        self.created_day = Window(86400)
        self.cloud_window = Window(3600)
        self.checks = asyncio.Semaphore(limits.password_checks)
        self.accounts = accounts
        # The website sets its own session lifetimes (expired rows go in report()).
        self.web_lifetime, self.web_idle = 7 * 86400, 86400
        # Signed-in Peer connections per account id (an admin's force sign-out closes them).
        self.chat_writers = {}
        self.started = time.time()
        self.version = code_version()
        self.recent = RECENT
        self.gate = gate or versions.Gate()
        self.restart = restart or versions.Restart()

    async def work(self, fn, *args):
        """Password hashing off the event loop, a bounded number at a time."""
        async with self.checks:
            return await asyncio.to_thread(fn, *args)

    # Failed sign-ins count per address and per account (a known account by
    # its id, so a rename does not reset the count), shared with the website.
    def failure_key(self, game, nick, row):
        return ('id', row['id']) if row is not None else (game, nick.lower())

    def locked(self, ip, key):
        return (self.failures.count(ip) >= self.limits.login_failures or
                self.account_failures.count(key) >= self.limits.account_failures)

    def failed(self, ip, key):
        self.failures.add(ip)
        self.account_failures.add(key)

    @staticmethod
    def typed(password):
        """The candidates for a password from a game client (bytes): as sent, then in capitals. The original's
        keyboard types only capitals and every account password is stored in capitals (the website and admin.py
        set capitals); a client whose system keyboard let lower case through still signs in, like on the website."""
        upper = password.upper()
        return [password] + ([upper] if upper != password else [])

    async def check_password(self, ip, game, nick, candidates):
        """(status, row) for a sign-in with any of `candidates` (bytes; the
        website also tries the capitals the game types). One failure counts
        once. Old verifiers are rehashed on success."""
        row = self.accounts.find(game, nick)
        key = self.failure_key(game, nick, row)
        if self.locked(ip, key):
            return LIMITED, None
        password = None
        if row is not None:
            for candidate in candidates:
                if await self.work(Accounts.matches, row, candidate):
                    password = candidate
                    break
        if password is None:
            self.failed(ip, key)
            return DENIED, None
        if row['disabled']:
            return SUSPENDED, None
        if self.accounts.needs_rehash(row):
            # Accounts from before the encrypted channel kept a verifier of the
            # MD5 digest; now that the server sees the password, store a current one.
            salt, kind, verifier = await self.work(self.accounts.verifier, password)
            self.accounts.set_password(row['id'], salt, kind, verifier, changed=False)
            log.info('account %d password verifier upgraded to %s', row['id'], kind)
            row = self.accounts.get(row['id'])
        return OK, row

    def creation_refused(self, ip):
        # Per-address limits apply on the internet; a LAN shares one router.
        if self.allow_any and (self.created_hour.count(ip) >= self.limits.accounts_per_hour or
                               self.created_day.count(ip) >= self.limits.accounts_per_day):
            log.warning('account creation refused for %s: rate limit', ip)
            return LIMITED
        if self.accounts.count() >= self.limits.accounts_total:
            log.warning('account creation refused: database full')
            return FULL
        return None

    async def create_account(self, ip, game, nick, password, legacy=False):
        """(status, account id)."""
        refused = self.creation_refused(ip)
        if refused is not None:
            return refused, 0
        if self.accounts.find(game, nick) is not None:
            return TAKEN, 0
        salt, kind, verifier = await self.work(self.accounts.verifier, password, legacy)
        account = self.accounts.create(game, nick, salt, kind, verifier)
        if account is None:
            return TAKEN, 0
        self.created_hour.add(ip)
        self.created_day.add(ip)
        log.info('account %d created from %s%s', account, ip, ' (clear-text request)' if legacy else '')
        return OK, account

    def ticket(self, game, row):
        now = time.monotonic()
        for old in [t for t, v in self.tickets.items() if v[0] < now]:
            del self.tickets[old]
        token = secrets.token_bytes(32)
        self.tickets[token] = (now + TICKET_SECONDS, game, row['id'], row['nick'])
        return token

    def redeem(self, token, game):
        entry = self.tickets.pop(token, None)
        if entry is None or entry[0] < time.monotonic() or entry[1] != game:
            return None
        return entry[2], entry[3]

    async def create(self, reader, writer):
        """TCP 29901: the encrypted account channel, or the original
        registration request (clear text: local mode only)."""
        head = await asyncio.wait_for(reader.readexactly(4), 60)
        if head == ACCOUNT_MAGIC:
            return await self.account(reader, writer)
        data = head + await asyncio.wait_for(reader.readuntil(b'\\final\\'), 60)
        parts = data[:-7].split(b'\\')
        if parts[:3] != [b'', b'newuser', b''] or len(parts) > 40:
            return
        params = fields(parts[3:])
        game, nick, password = params[b'gamename'], params[b'nick'].decode('ascii'), params[b'pass']
        if game not in self.keys or not NICK.fullmatch(nick) or not 1 <= len(password) <= 30:
            return
        if any(c < 32 or c > 126 for c in password):
            return
        ip = writer.get_extra_info('peername')[0]
        if self.allow_any:
            log.warning('clear-text account creation from %s refused', ip)
            writer.write(b'\\nur\\516\\final\\')
            return
        status, account = await self.create_account(ip, game, nick, password, legacy=True)
        writer.write(b'\\nur\\0\\pid\\%d\\final\\' % account if status == OK else b'\\nur\\516\\final\\')

    async def account(self, reader, writer):
        ip = writer.get_extra_info('peername')[0]
        bucket = self.handshakes.get(ip)
        if bucket is None:
            if len(self.handshakes) > 65536:
                self.handshakes.clear()
            rate = self.limits.handshakes_per_ip
            bucket = self.handshakes[ip] = Bucket(rate, rate * 5)
        if not bucket.take():
            log.warning('account channel from %s refused: rate limit', ip)
            return
        client = await asyncio.wait_for(reader.readexactly(32), 10)
        ephemeral = secrets.token_bytes(32)
        public = seal.public_key(ephemeral)
        transcript = hashlib.sha256(ACCOUNT_MAGIC + client + self.public + public).digest()
        shared = seal.x25519(ephemeral, client) + seal.x25519(self.secret, client)
        keys = seal.hkdf(shared, transcript, ACCOUNT_INFO, 64)
        inbound, outbound = keys[:32], keys[32:]
        writer.write(self.public + public + seal.seal(outbound, record_nonce(0), b'', transcript))
        await writer.drain()
        size = int.from_bytes(await asyncio.wait_for(reader.readexactly(2), 30), 'big')
        if not 17 <= size <= 512:
            return
        request = seal.open_sealed(inbound, record_nonce(0), await asyncio.wait_for(reader.readexactly(size), 30))
        if request is None:
            return
        channel = CloudChannel(reader, writer, inbound, outbound)
        if request and request[0] in CLOUD_OPS:
            return await self.cloud_request(ip, request, channel)
        reply = await self.account_request(ip, request)
        await channel.send(reply)

    def cloud_fields(self, info):
        size, sha, uploaded, platform, version, profile, saved = info[:7]
        return b''.join(pack(v) for v in (str(size).encode(), sha, str(uploaded).encode(), platform.encode(),
                                          version.encode(), profile.encode('latin-1'), str(saved).encode()))

    async def cloud_request(self, ip, request, channel):
        """Cross-save requests (OP_CLOUD_*), authenticated like LOGIN on the same channel."""
        parsed = request_fields(request)
        if parsed is None:
            return await channel.send(bytes([BAD_REQUEST]))
        op, values = parsed
        if len(values) != (9 if op == OP_CLOUD_UPLOAD else 3):
            return await channel.send(bytes([BAD_REQUEST]))
        game, nick, password = values[:3]
        if game not in self.keys:
            return await channel.send(bytes([DISABLED]))
        try:
            nick = nick.decode('ascii')
        except UnicodeError:
            return await channel.send(bytes([BAD_REQUEST]))
        if not NICK.fullmatch(nick) or not 1 <= len(password) <= 30 or any(c < 32 or c > 126 for c in password):
            return await channel.send(bytes([BAD_REQUEST]))
        status, row = await self.check_password(ip, game, nick, self.typed(password))
        if status != OK:
            return await channel.send(bytes([status]))
        account = row['id']
        if self.cloud_window.count(account) >= self.limits.cloud_ops:
            log.warning('account %d cross-save refused: rate limit', account)
            return await channel.send(bytes([LIMITED]))
        self.cloud_window.add(account)
        info = self.accounts.cloud_info(account)
        if op == OP_CLOUD_INFO:
            return await channel.send(bytes([OK]) + (pack(b'1') + self.cloud_fields(info) if info else pack(b'0')))
        if op == OP_CLOUD_DELETE:
            gone = self.accounts.cloud_delete(account)
            if gone:
                log.info('account %d cross-save deleted', account)
            return await channel.send(bytes([OK if gone else EMPTY]))
        if op == OP_CLOUD_DOWNLOAD:
            if info is None:
                return await channel.send(bytes([EMPTY]))
            # the database stays on this thread; decompressing and checking runs on a worker
            data = await asyncio.to_thread(cloud_unpack, *self.accounts.cloud_raw(account))
            await channel.send(bytes([OK]) + self.cloud_fields(info))
            for at in range(0, len(data), CLOUD_CHUNK):
                await channel.send(data[at:at + CLOUD_CHUNK])
            log.info('account %d cross-save downloaded (%d bytes)', account, len(data))
            return
        # upload
        size, sha, platform, version, profile, saved = values[3:]
        try:
            size, saved = int(size), int(saved)
            platform, version, profile = platform.decode('ascii'), version.decode('ascii'), profile.decode('latin-1')
        except (ValueError, UnicodeError):
            return await channel.send(bytes([BAD_REQUEST]))
        if size <= 0 or len(sha) != 32 or len(platform) > 32 or len(version) > 32 or not 1 <= len(profile) <= 15 \
                or not 0 <= saved < 1 << 40:
            return await channel.send(bytes([BAD_REQUEST]))
        if size > self.limits.cloud_bytes:
            log.warning('account %d cross-save refused: %d bytes over the cap', account, size)
            return await channel.send(bytes([TOO_LARGE]))
        if self.accounts.cloud_total() >= self.limits.cloud_total:
            log.warning('account %d cross-save refused: storage full', account)
            return await channel.send(bytes([FULL]))
        await channel.send(bytes([OK]))
        data = bytearray()
        while len(data) < size:
            chunk = await channel.receive(CLOUD_CHUNK)
            if chunk is None or len(data) + len(chunk) > size:
                return await channel.send(bytes([BAD_REQUEST]))
            data += chunk
        data = bytes(data)
        if hashlib.sha256(data).digest() != sha:
            log.warning('account %d cross-save upload failed its checksum', account)
            return await channel.send(bytes([BAD_REQUEST]))
        packed = await asyncio.to_thread(zlib.compress, data, 9)
        stored = self.accounts.cloud_put(account, data, platform, version, profile, saved, packed)
        log.info('account %d cross-save uploaded from %s: %d bytes, %d stored', account, platform, size, stored)
        await channel.send(bytes([OK]) + self.cloud_fields(self.accounts.cloud_info(account)))

    async def account_request(self, ip, request):
        op, values, at = request[0], [], 1
        while at < len(request):
            size = request[at]
            values.append(request[at + 1:at + 1 + size])
            at += 1 + size
        # The game's version (and for CREATE / LOGIN its platform) follow in builds with the version check.
        fields = (1, 2) if op == OP_NEWS else (3, 5)
        if at != len(request) or op not in (OP_CREATE, OP_LOGIN, OP_NEWS) or len(values) not in fields:
            return bytes([BAD_REQUEST])
        if values[0] not in self.keys:
            return bytes([DISABLED])
        versioned = len(values) == fields[1]
        version = values[fields[0]] if versioned else None
        if versioned and any(len(v) > 32 or not FIELD.fullmatch(v) for v in values[fields[0]:]):
            return bytes([BAD_REQUEST])
        verdict, latest, minimum = self.gate.check(version)
        if op == OP_NEWS:
            if verdict == versions.UPDATE and not versioned:
                return bytes([OK]) + versions.OLD_CLIENT_NEWS.encode('utf-8')
            if not versioned:
                return bytes([OK]) + self.accounts.news().encode('utf-8')
            left = self.restart.seconds(time.time())
            return bytes([OK]) + pack(b'' if left is None else str(left).encode()) + \
                self.accounts.news().encode('utf-8')
        if verdict == versions.UPDATE:
            platform = values[4].decode('ascii') if versioned else 'unknown'
            shown = version.decode('ascii', 'replace') if versioned else 'none'
            log.info('%s refused for game version %s (%s) from %s: minimum %s',
                     'sign-in' if op == OP_LOGIN else 'account creation', shown, platform, ip, minimum)
            if not versioned:
                return bytes([DISABLED])
            return bytes([UPDATE_REQUIRED]) + pack(latest.encode()) + pack(minimum.encode())
        notice = pack((latest if verdict == versions.NEWER else '').encode()) if versioned else b''
        game, nick, password = values[:3]
        try:
            nick = nick.decode('ascii')
        except UnicodeError:
            return bytes([BAD_REQUEST])
        if not NICK.fullmatch(nick) or not 1 <= len(password) <= 30 or any(c < 32 or c > 126 for c in password):
            return bytes([BAD_REQUEST])
        if op == OP_CREATE:
            status, account = await self.create_account(ip, game, nick, password)
            return bytes([status]) + (pack(str(account).encode()) + notice if status == OK else b'')
        status, row = await self.check_password(ip, game, nick, self.typed(password))
        if status != OK:
            return bytes([status])
        return bytes([OK]) + pack(str(row['id']).encode()) + pack(row['nick'].encode()) + \
            pack(self.ticket(game, row)) + notice

    def friend_entries(self, game, me):
        invites = self.accounts.invites_for(me)
        sent = {other: answer for inviter, other, room, answer, _ in invites if inviter == me}
        received = {inviter: room for inviter, other, room, answer, _ in invites if other == me and not answer}
        for other, name, kind in self.accounts.friend_list(me):
            flags, activity, crc = 0, 0, 0
            if kind == 'sent':
                flags = F_SENTREQUEST
            elif kind == 'received':
                flags = F_RECEIVEDREQUEST
            else:
                friend = self.present.get((game, other))
                if friend is not None and friend.visible:
                    flags |= F_ONLINE | (F_VOICE if friend.voice else 0)
                    activity, crc = friend.activity(), friend.crc
                    if activity == 3:
                        flags |= F_PLAYING
                    room = friend.staging()
                    users = self.rooms.get(room, {}) if room else {}
                    if room and len(users) == 1 and room not in self.passwords and activity == 2:
                        flags |= F_JOINABLE
                if other in sent:
                    flags |= F_SENTINVITE | {1: F_INVITEACCEPTED, 2: F_INVITEREJECTED}.get(sent[other], 0)
                room = received.get(other)
                if room and friend is not None and room in friend.joined and len(self.rooms.get(room, {})) < 2:
                    flags |= F_RECEIVEDINVITE | F_JOINABLE | F_ONLINE
            yield other, name, flags, activity, crc

    def push_friends(self, game, account):
        """Send `account` its whole list (when it is online)."""
        me = self.present.get((game, account))
        if me is None:
            return
        for other, name, flags, activity, crc in self.friend_entries(game, account):
            me.send(f':s 820 {me.nick} {other} {name} {flags} {activity} {crc}')
        me.send(f':s 821 {me.nick} :End')

    def friends_changed(self, game, *accounts):
        """`accounts` changed: refresh them and every list that shows them."""
        targets = set(accounts)
        for account in accounts:
            targets.update(self.accounts.watchers(account))
        for account in targets:
            self.push_friends(game, account)

    def room_accounts(self, game, room):
        ids = []
        for (g, account), presence in self.present.items():
            if g == game and room in presence.joined:
                ids.append(account)
        return ids

    def friend_command(self, game, me, presence, cmd, args):
        """One friends command; returns the 822 reply (op, status, id)."""
        parts = args.split()
        if cmd == 'PRESENCE':
            if len(parts) != 4 or not all(re.fullmatch('-?[0-9]{1,11}', v) for v in parts):
                return 'PRESENCE', FRIEND_INVALID, 0
            presence.mission, presence.crc = parts[0] == '1', int(parts[1]) & 0xffffffff
            presence.voice, presence.visible = parts[2] == '1', parts[3] == '1'
            self.friends_changed(game, me)
            return None
        op = parts[0].upper() if cmd == 'FRIEND' and parts else cmd
        target = parts[1] if cmd == 'FRIEND' and len(parts) == 2 else parts[0] if cmd != 'FRIEND' and parts else ''
        if op == 'ADD':
            row = self.accounts.find(game, target) if NICK.fullmatch(target) else None
        else:
            row = self.accounts.get(int(target)) if re.fullmatch('[0-9]{1,10}', target) else None
        if row is None or row['game'] != game:
            return op, FRIEND_INVALID, 0
        other = row['id']
        status = FRIEND_OK
        if op == 'ADD':
            result = self.accounts.request_friend(me, other)
            status = {'ok': FRIEND_OK, 'friends': FRIEND_OK, 'full': FRIEND_FULL}.get(result, FRIEND_DENIED)
        elif op == 'ACCEPT':
            status = FRIEND_OK if self.accounts.accept_friend(me, other) else FRIEND_INVALID
        elif op in ('REJECT', 'BLOCK'):
            status = FRIEND_OK if self.accounts.reject_friend(me, other, op == 'BLOCK') else FRIEND_INVALID
        elif op == 'REMOVE':
            status = FRIEND_OK if self.accounts.remove_friend(me, other) else FRIEND_INVALID
        elif op == 'INVITE':
            room = presence.staging()
            if not room or len(self.rooms.get(room, {})) >= 2:
                status = FRIEND_INVALID
            elif self.accounts.invite(me, other, room, self.limits.invite_seconds) is None:
                status = FRIEND_DENIED
        elif op == 'UNINVITE':
            status = FRIEND_OK if self.accounts.revoke_invite(me, other) else FRIEND_INVALID
        elif op == 'ANSWER':
            if len(parts) != 2 or parts[1] not in ('0', '1'):
                return op, FRIEND_INVALID, other
            answered = self.accounts.answer_invite(me, other, parts[1] == '1')
            if answered is None:
                status = FRIEND_INVALID
            elif parts[1] == '1':
                presence.send(f':s 823 {presence.nick} {other} {row["nick"]} ~{answered[1].hex()}')
        else:
            return op, FRIEND_INVALID, 0
        if status == FRIEND_OK:
            log.info('friends: %d %s %d', me, op.lower(), other)
            self.friends_changed(game, me, other)
        return op, status, other

    async def chat(self, reader, writer):
        hello = (await asyncio.wait_for(reader.readline(), 60)).strip().split()
        if hello[:3] != [b'CRYPT', b'des', b'1'] or len(hello) != 4 or hello[3] not in self.keys:
            return
        game = hello[3]
        key = self.keys[game]
        ip = writer.get_extra_info('peername')[0]
        a, b = (secrets.token_hex(8).encode() for _ in range(2))
        writer.write(b':s 705 * ' + a + b' ' + b + b'\r\n')
        rx, tx = ChatStream(a, key), ChatStream(b, key)
        buffer = b''
        nick = None
        account = None
        account_id = 0  # a signed-in account (guests have none): the friends list's id
        presence = None
        lobby = '#GSP!' + game.decode()
        joined = set()
        lines = Bucket(self.limits.chat_lines, self.limits.chat_lines * 2)

        def send(line):
            if writer.transport.get_write_buffer_size() > 65536:
                writer.close()
                return
            writer.write(tx.apply((line + '\r\n').encode()))

        def staging_changed(room):
            # A guest joining or leaving also changes host availability.
            if room != lobby:
                members = self.room_accounts(game, room)
                if account_id and account_id not in members:
                    members.append(account_id)
                self.friends_changed(game, *members)

        def part(room, kicked_by=None):
            if room in joined:
                users = self.rooms[room]
                for target in users.values():
                    if kicked_by:
                        target(f':{kicked_by}!u@local KICK {room} {nick} :Removed')
                    else:
                        target(f':{nick}!u@local PART {room}')
                del self.departures[room, nick]
                del users[nick]
                self.flags.pop((room, nick), None)
                joined.remove(room)
                if not users:
                    del self.rooms[room]
                    self.passwords.pop(room, None)
                if room != lobby and account_id:
                    # Invites into a room end when the inviter leaves it.
                    invitees = self.accounts.revoke_invites(account_id)
                    if invitees:
                        self.friends_changed(game, *invitees)
                staging_changed(room)

        try:
            while True:
                while b'\r\n' not in buffer:
                    if len(buffer) > 4096:
                        return
                    chunk = await asyncio.wait_for(reader.read(2048), 600 if nick else 60)
                    if not chunk:
                        return
                    buffer += rx.apply(chunk)
                raw, buffer = buffer.split(b'\r\n', 1)
                if not lines.take():
                    log.warning('chat connection from %s closed: line rate', ip)
                    return
                cmd, _, args = raw.decode('utf-8').partition(' ')
                if any(ord(c) < 32 for c in args):
                    return
                if cmd == 'QUIT':
                    return
                if cmd == 'LOGIN' and not account:
                    _, _, digest, identity = args.split(' ', 3)
                    user = identity[1:].split('@')[0]
                    if not NICK.fullmatch(user):
                        return
                    if re.fullmatch('[0-9a-f]{64}', digest):
                        # A ticket from the encrypted account channel.
                        redeemed = self.redeem(bytes.fromhex(digest), game)
                        if redeemed is None or redeemed[1].lower() != user.lower():
                            send(':s 464 * :Login failed')
                            return
                        number, account = redeemed
                        row = self.accounts.get(number)
                        if row is None or row['disabled']:
                            send(':s 464 * :Login failed')
                            return
                        account_id = number
                        self.chat_writers.setdefault(account_id, set()).add(writer)
                        send(f':s 707 * {number} {number}')
                        continue
                    if not re.fullmatch('[0-9a-f]{32}', digest):
                        return
                    # The original password digest: clear-text equivalent, local mode only,
                    # and only for accounts that still hold the original verifier.
                    row = self.accounts.find(game, user)
                    key = self.failure_key(game, user, row)
                    if self.allow_any or self.locked(ip, key):
                        if self.allow_any:
                            log.warning('clear-text login from %s refused', ip)
                        send(':s 464 * :Login failed')
                        return
                    if (not row or row['scheme'] != LEGACY or
                            not await self.work(Accounts.matches, row, digest.encode('ascii'), True)):
                        self.failed(ip, key)
                        send(':s 464 * :Login failed')
                        return
                    if row['disabled']:
                        send(':s 464 * :Login failed')
                        return
                    account = row['nick']
                    account_id = row['id']
                    self.chat_writers.setdefault(account_id, set()).add(writer)
                    send(f':s 707 * {row["id"]} {row["id"]}')
                elif cmd == 'USRIP':
                    send(':s 302 * :u@' + ip)
                elif cmd == 'NICK' and not nick:
                    if not NICK.fullmatch(args):
                        return
                    if not account and re.fullmatch(r'fswps2[0-9]{1,10}', args):
                        if self.accounts.find(game, args) is None:
                            account = args
                    if account != args or (game, args.lower()) in self.online:
                        send(':s 433 * :Nickname in use')
                        return
                    nick = args
                    self.online.add((game, nick.lower()))
                    send(f':s 001 {nick} :Welcome')
                    if account_id:
                        # A second sign-in of the same account replaces the first one's presence.
                        presence = self.present[game, account_id] = Presence(send, nick, joined, lobby)
                        self.friends_changed(game, account_id)
                elif not nick:
                    continue
                elif cmd == 'JOIN':
                    room, _, supplied = args.partition(' ')
                    if room != lobby and not re.fullmatch(re.escape(lobby) + r'!M\w{8}M', room):
                        return
                    if len(supplied) > 30 or ' ' in supplied:
                        return
                    invited = supplied.startswith('~')
                    if invited and (room not in self.rooms or not account_id or not re.fullmatch(
                            '~[0-9a-f]{24}', supplied) or not self.accounts.invite_token(
                            bytes.fromhex(supplied[1:]), account_id, room)):
                        send(f':s 475 {nick} {room} :Invite expired')
                        continue
                    if room not in self.rooms and len(self.rooms) >= self.limits.rooms:
                        send(f':s 471 {nick} {room} :Room full')
                        continue
                    if room != lobby and room not in self.rooms and supplied:
                        self.passwords[room] = supplied
                    if room in self.passwords and not invited and not hmac.compare_digest(
                            self.passwords[room].encode(), supplied.encode()):
                        send(f':s 475 {nick} {room} :Incorrect room password')
                        continue
                    users = self.rooms.setdefault(room, {})
                    if room != lobby and len(users) >= 2:
                        send(f':s 471 {nick} {room} :Room full')
                        continue
                    users[nick] = send
                    self.departures[room, nick] = part
                    joined.add(room)
                    for target in users.values():
                        target(f':{nick}!u@local JOIN :{room}')
                    if room == lobby:
                        # The title room can hold everyone online: name at
                        # most a page of members instead of the whole list.
                        send(f':s 353 {nick} = {room} :@' + ' '.join(list(users)[-64:]))
                    else:
                        send(f':s 353 {nick} = {room} :@' + ' '.join(users))
                    for member in users:
                        flags = self.flags.get((room, member))
                        if flags:
                            send(f':s 702 {nick} {room} {member} BCAST :\\b_flags\\{flags}')
                    send(f':s 366 {nick} {room} :End')
                    staging_changed(room)
                elif cmd == 'MODE':
                    room, _, mode = args.partition(' ')
                    if room in joined and room != lobby and next(iter(self.rooms[room])) == nick:
                        if mode.startswith('+k ') and 0 < len(mode[3:]) <= 30 and ' ' not in mode[3:]:
                            self.passwords[room] = mode[3:]
                        elif mode.startswith('-k '):
                            self.passwords.pop(room, None)
                elif cmd == 'SETCKEY':
                    room, member, value = args.split(' ', 2)
                    if room not in joined or room == lobby or member != nick:
                        continue
                    flags = value.removeprefix(':\\b_flags\\')
                    if not re.fullmatch('sr?h?', flags):
                        continue
                    users = self.rooms[room]
                    flags = flags.rstrip('h') + ('h' if next(iter(users)) == nick else '')
                    self.flags[room, nick] = flags
                    for name, target in users.items():
                        target(f':s 702 {name} {room} {nick} BCAST :\\b_flags\\{flags}')
                elif cmd == 'KICK':
                    room, _, member = args.partition(' ')
                    if room in joined and room != lobby and member != nick:
                        users = self.rooms[room]
                        if next(iter(users)) == nick and member in users:
                            self.departures[room, member](room, nick)
                elif cmd == 'PART':
                    part(args.split()[0])
                elif cmd in ('FRIENDS', 'FRIEND', 'INVITE', 'UNINVITE', 'ANSWER', 'PRESENCE'):
                    op = cmd
                    if not account_id:
                        send(f':s 822 {nick} {op} {FRIEND_DENIED} 0')  # guests have no friends list
                    elif cmd == 'FRIENDS':
                        self.push_friends(game, account_id)
                    elif not self.friend_ops[account_id].take():
                        send(f':s 822 {nick} {op} {FRIEND_LIMITED} 0')
                    else:
                        reply = self.friend_command(game, account_id, presence, cmd, args)
                        if reply:
                            send(f':s 822 {nick} {reply[0]} {reply[1]} {reply[2]}')
                elif cmd == 'PRIVMSG':
                    room, _, text = args.partition(' :')
                    if room in joined and len(text) <= 400:
                        for name, target in self.rooms[room].items():
                            if name != nick:
                                target(f':{nick}!u@local PRIVMSG {room} :{text}')
                await writer.drain()
        finally:
            writers = self.chat_writers.get(account_id)
            if writers is not None:
                writers.discard(writer)
                if not writers:
                    del self.chat_writers[account_id]
            for room in list(joined):
                part(room)
            if nick:
                self.online.discard((game, nick.lower()))
            if presence is not None and self.present.get((game, account_id)) is presence:
                del self.present[game, account_id]
                self.friends_changed(game, account_id)

    def sign_out(self, account):
        """Close the account's game connections, website sessions and
        unused tickets; the number of game connections closed."""
        writers = list(self.chat_writers.get(account, ()))
        for writer in writers:
            writer.close()
        for token in [t for t, v in self.tickets.items() if v[2] == account]:
            del self.tickets[token]
        self.accounts.close_sessions(account)
        return len(writers)

    def status(self):
        """The numbers of the periodic status line, for the admin panel."""
        nat, relays = self.negotiator.stats()
        return {'connections': sum(self.connections.values()), 'online': len(self.online),
                'rooms': len(self.rooms), 'listings': len(self.directory.hosts), 'nat': nat, 'relays': relays,
                'accounts': self.accounts.count(), 'sessions': self.accounts.session_count(),
                'signed_in': len(self.chat_writers),
                'missions': sum(1 for p in self.present.values() if p.mission)}

    async def serve(self, handler, reader, writer):
        peer = writer.get_extra_info('peername')
        ip = peer[0] if peer else ''
        counted = False
        try:
            if not self.allow_any and not local(ip):
                return
            total = sum(self.connections.values())
            if total >= self.limits.clients or self.connections.get(ip, 0) >= self.limits.clients_per_ip:
                log.warning('connection from %s refused: connection limit', ip)
                return
            self.connections[ip] = self.connections.get(ip, 0) + 1
            counted = True
            # The account channel: each step has its own timeout; a whole cross-save transfer may take minutes.
            await asyncio.wait_for(handler(reader, writer), 900 if handler.__name__ == 'create' else None)
            await writer.drain()
        except (ValueError, KeyError, IndexError, UnicodeError, ConnectionError, OSError, sqlite3.Error,
                asyncio.IncompleteReadError, asyncio.LimitOverrunError, asyncio.TimeoutError):
            pass
        finally:
            if counted:
                self.connections[ip] -= 1
                if not self.connections[ip]:
                    del self.connections[ip]
            writer.close()

    async def publish_status(self, path, period):
        """The status numbers as JSON for the self-updater (updater.py waits until nobody is online), rewritten
        every `period` seconds and removed at shutdown."""
        path = Path(path)
        try:
            while True:
                state = dict(self.status(), time=int(time.time()), pid=os.getpid(), release=self.version[0])
                temporary = path.with_name(path.name + '.tmp')
                try:
                    temporary.write_text(json.dumps(state), encoding='ascii')
                    os.replace(temporary, path)
                except OSError as error:
                    log.warning('status file %s: %s', path, error)
                await asyncio.sleep(period)
        finally:
            try:
                path.unlink()
            except OSError:
                pass

    async def report(self, period):
        while True:
            await asyncio.sleep(period)
            now = time.monotonic()
            self.negotiator.expire(now)
            # After ten idle seconds a friend command bucket is full again.
            for account, bucket in list(self.friend_ops.items()):
                if now - bucket.stamp >= 10:
                    del self.friend_ops[account]
            nat, relays = self.negotiator.stats()
            self.accounts.expire_sessions(self.web_lifetime, self.web_idle)
            log.info('status: %d connections, %d online, %d rooms, %d listings, %d NAT sessions, %d relays, '
                     '%d accounts, %d website sessions', sum(self.connections.values()), len(self.online),
                     len(self.rooms), len(self.directory.hosts), nat, relays, self.accounts.count(),
                     self.accounts.session_count())


def setup_logging(config):
    handlers = [logging.StreamHandler(sys.stderr)]
    path = config.get('server', 'log', fallback='')
    if path:
        handlers.append(logging.handlers.RotatingFileHandler(
            path, maxBytes=config.getint('server', 'log_bytes', fallback=10 * 1024 * 1024),
            backupCount=config.getint('server', 'log_files', fallback=5), encoding='utf-8'))
    for handler in handlers:
        handler.setFormatter(logging.Formatter('%(asctime)s %(levelname)s %(message)s'))
        log.addHandler(handler)
    log.addHandler(RecentLog())
    log.setLevel(config.get('server', 'log_level', fallback='INFO').upper())


def read_config(path):
    config = configparser.ConfigParser(interpolation=None)
    if not config.read(path):
        raise ValueError(f'Cannot read {path}')
    return config


async def main(path):
    config = read_config(path)
    setup_logging(config)
    ip = config.get('server', 'bind', fallback='127.0.0.1')
    allow = config.get('server', 'allow', fallback='local')
    if allow not in ('local', 'any'):
        raise ValueError('allow must be local or any')
    if allow == 'local' and ip not in ('0.0.0.0', 'localhost') and not local(ip):
        raise ValueError('A public bind address needs allow = any')
    keys = {name.encode(): value.encode() for name, value in config['games'].items() if value}
    if not keys or not all(GAME.fullmatch(name) for name in keys):
        raise ValueError('Set a title key for each game in [games]')
    limits = Limits(config['limits'] if config.has_section('limits') else None)
    accounts = Accounts(config['server']['database'], config.getint('server', 'password_cost', fallback=16))
    secret = load_key(config.get('server', 'key', fallback='account.key'))
    gate = versions.Gate(config['versions'] if config.has_section('versions') else None,
                         config.get('update', 'latest_file', fallback=''))
    service = Service(keys, accounts, limits, allow == 'any', secret, gate,
                      versions.Restart(config.get('update', 'restart_file', fallback='')))
    log.info('account key %s', service.public.hex())
    loop = asyncio.get_running_loop()
    # (the defaults; the tests' FSW_WARRIORSPY_PORTS: tools/warriorspy/ports.py)
    used = ports.current()
    await loop.create_datagram_endpoint(lambda: service.directory, local_addr=(ip, used['master']))
    await loop.create_datagram_endpoint(lambda: service.negotiator, local_addr=(ip, used['natneg']))
    servers = []
    for port, handler in [(used['account'], service.create), (used['chat'], service.chat),
                          (used['list'], service.directory.master)]:
        async def accept(reader, writer, fn=handler):
            await service.serve(fn, reader, writer)
        servers.append(await asyncio.start_server(accept, ip, port, limit=8192, backlog=256))
    web = ''
    if config.has_section('web'):
        section = config['web']
        site = Website(service, section, allow == 'any', Bucket, local)
        web_ip, web_port = section.get('bind', '127.0.0.1'), section.getint('port', fallback=8090)
        servers.append(await asyncio.start_server(site.handle, web_ip, web_port, limit=8192, backlog=256))
        web = f'; website http://{web_ip}:{web_port}/'
    log.info('listening on %s (%s clients): TCP %d, %d, %d; UDP %d, %d%s', ip, allow, used['account'], used['chat'],
             used['list'], used['master'], used['natneg'], web)
    print('WarriorSpy ready', flush=True)
    stop = asyncio.Event()
    for signum in (signal.SIGTERM, signal.SIGINT):
        loop.add_signal_handler(signum, stop.set)
    tasks = [asyncio.create_task(service.report(config.getint('server', 'status_seconds', fallback=600)))]
    if config.get('update', 'status_file', fallback=''):
        tasks.append(asyncio.create_task(service.publish_status(config.get('update', 'status_file'), 15)))
    minimum, latest = versions.text(gate.minimum), gate.latest()
    log.info('game versions: minimum %s, newest release %s', minimum, versions.text(latest) if latest else 'unknown')
    tasks += [asyncio.create_task(server.serve_forever()) for server in servers]
    await stop.wait()
    for token in list(service.negotiator.relays):
        service.negotiator.close(token, 'shutdown')
    log.info('stopped')
    for task in tasks:
        task.cancel()
    await asyncio.gather(*tasks, return_exceptions=True)


if __name__ == '__main__':
    os.umask(0o077)
    if len(sys.argv) == 3 and sys.argv[1] == '--public-key':
        # Run from the server's working directory (where the key lives).
        print(seal.public_key(load_key(read_config(sys.argv[2]).get('server', 'key', fallback='account.key'))).hex())
    else:
        asyncio.run(main(Path(sys.argv[1])))
