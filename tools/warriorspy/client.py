# SPDX-License-Identifier: MIT
"""A Python client for the encrypted account channel (TCP 29901), the same
exchange as fsw/network/account.cpp. Used by the tests and healthcheck.py."""
import hashlib
import secrets
import socket

import ports
import seal

MAGIC, INFO = b'WSA1', b'WarriorSpy account v1'
OP_CREATE, OP_LOGIN, OP_NEWS = 1, 2, 7
# cross-save (server.py OP_CLOUD_*; crosssave.py drives the transfers)
OP_CLOUD_INFO, OP_CLOUD_UPLOAD, OP_CLOUD_DOWNLOAD, OP_CLOUD_DELETE = 3, 4, 5, 6


def nonce(counter):
    return bytes(4) + counter.to_bytes(8, 'big')


def read_exactly(sock, count):
    data = b''
    while len(data) < count:
        chunk = sock.recv(count - len(data))
        if not chunk:
            raise ConnectionError('closed')
        data += chunk
    return data


class Channel:
    """One handshake; `key` is the server's static key it showed."""

    def __init__(self, host, timeout=10):
        self.sock = socket.create_connection((host, ports.port('account')), timeout)
        secret = secrets.token_bytes(32)
        mine = seal.public_key(secret)
        self.sock.sendall(MAGIC + mine)
        hello = read_exactly(self.sock, 80)
        self.key, theirs, tag = hello[:32], hello[32:64], hello[64:]
        transcript = hashlib.sha256(MAGIC + mine + self.key + theirs).digest()
        keys = seal.hkdf(seal.x25519(secret, theirs) + seal.x25519(secret, self.key), transcript, INFO, 64)
        self.outbound, self.inbound = keys[:32], keys[32:]
        if seal.open_sealed(self.inbound, nonce(0), tag, transcript) != b'':
            raise ValueError('the server did not prove its key')

    def send_raw(self, sealed):
        self.sock.sendall(len(sealed).to_bytes(2, 'big') + sealed)

    def request(self, op, *values):
        """(status, [fields]) or None when the server closed without a reply."""
        body = bytes([op]) + b''.join(bytes([len(v)]) + v for v in values)
        self.send_raw(seal.seal(self.outbound, nonce(0), body))
        return self.reply()

    def request_raw(self, op, *values):
        """The reply's plain bytes (NEWS: status then text), or None when the server closed."""
        body = bytes([op]) + b''.join(bytes([len(v)]) + v for v in values)
        self.send_raw(seal.seal(self.outbound, nonce(0), body))
        try:
            size = int.from_bytes(read_exactly(self.sock, 2), 'big')
            return seal.open_sealed(self.inbound, nonce(1), read_exactly(self.sock, size))
        except (ConnectionError, OSError):
            return None

    def reply(self):
        try:
            size = int.from_bytes(read_exactly(self.sock, 2), 'big')
            plain = seal.open_sealed(self.inbound, nonce(1), read_exactly(self.sock, size))
        except (ConnectionError, OSError):
            return None
        if not plain:
            raise ValueError('bad reply')
        values, at = [], 1
        while at < len(plain):
            values.append(plain[at + 1:at + 1 + plain[at]])
            at += 1 + plain[at]
        return plain[0], values

    def close(self):
        self.sock.close()


def call(host, op, game, nick, password):
    channel = Channel(host)
    try:
        return channel.request(op, game, nick.encode(), password.encode())
    finally:
        channel.close()
