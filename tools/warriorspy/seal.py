# SPDX-License-Identifier: MIT
"""Primitives of the encrypted account channel, in plain Python so the server
keeps to the standard library: X25519 (RFC 7748), ChaCha20-Poly1305
(RFC 8439) and HKDF-SHA256 (RFC 5869). The game client uses OpenSSL's EVP
versions of the same algorithms (fsw/network/account.cpp).

Only short account messages pass through these (one request and one reply
per connection); gameplay and chat do not."""
import hashlib
import hmac
import struct

P = 2**255 - 19
A24 = 121665


def _clamp(scalar):
    k = bytearray(scalar)
    k[0] &= 248
    k[31] &= 127
    k[31] |= 64
    return int.from_bytes(k, 'little')


def x25519(scalar, point):
    """RFC 7748 section 5: Montgomery ladder over a fixed 255 steps with an
    arithmetic swap (no branch on key bits)."""
    if len(scalar) != 32 or len(point) != 32:
        raise ValueError('X25519 needs 32-byte inputs')
    k = _clamp(scalar)
    u = int.from_bytes(point, 'little') & ((1 << 255) - 1)
    x1, x2, z2, x3, z3, swap = u, 1, 0, u, 1, 0
    for t in range(254, -1, -1):
        bit = (k >> t) & 1
        swap ^= bit
        mask = -swap
        d = mask & (x2 ^ x3)
        x2, x3 = x2 ^ d, x3 ^ d
        d = mask & (z2 ^ z3)
        z2, z3 = z2 ^ d, z3 ^ d
        swap = bit
        a, b = (x2 + z2) % P, (x2 - z2) % P
        aa, bb = a * a % P, b * b % P
        e = (aa - bb) % P
        c, d_ = (x3 + z3) % P, (x3 - z3) % P
        da, cb = d_ * a % P, c * b % P
        x3 = (da + cb) ** 2 % P
        z3 = x1 * (da - cb) ** 2 % P
        x2 = aa * bb % P
        z2 = e * (aa + A24 * e) % P
    mask = -swap
    d = mask & (x2 ^ x3)
    x2 ^= d
    d = mask & (z2 ^ z3)
    z2 ^= d
    out = (x2 * pow(z2, P - 2, P) % P).to_bytes(32, 'little')
    if out == bytes(32):
        raise ValueError('X25519 produced the all-zero value')
    return out


BASE = (9).to_bytes(32, 'little')


def public_key(secret):
    return x25519(secret, BASE)


def _rotl(v, n):
    return ((v << n) | (v >> (32 - n))) & 0xffffffff


def _block(key_words, counter, nonce_words):
    state = [0x61707865, 0x3320646e, 0x79622d32, 0x6b206574, *key_words, counter, *nonce_words]
    w = list(state)
    for _ in range(10):
        for a, b, c, d in ((0, 4, 8, 12), (1, 5, 9, 13), (2, 6, 10, 14), (3, 7, 11, 15),
                           (0, 5, 10, 15), (1, 6, 11, 12), (2, 7, 8, 13), (3, 4, 9, 14)):
            w[a] = (w[a] + w[b]) & 0xffffffff
            w[d] = _rotl(w[d] ^ w[a], 16)
            w[c] = (w[c] + w[d]) & 0xffffffff
            w[b] = _rotl(w[b] ^ w[c], 12)
            w[a] = (w[a] + w[b]) & 0xffffffff
            w[d] = _rotl(w[d] ^ w[a], 8)
            w[c] = (w[c] + w[d]) & 0xffffffff
            w[b] = _rotl(w[b] ^ w[c], 7)
    return struct.pack('<16I', *((x + y) & 0xffffffff for x, y in zip(w, state)))


def chacha20(key, counter, nonce, data):
    key_words = struct.unpack('<8I', key)
    nonce_words = struct.unpack('<3I', nonce)
    out = bytearray()
    for i in range(0, len(data), 64):
        stream = _block(key_words, counter + i // 64, nonce_words)
        chunk = data[i:i + 64]
        out += bytes(x ^ y for x, y in zip(chunk, stream))
    return bytes(out)


def poly1305(key, message):
    r = int.from_bytes(key[:16], 'little') & 0x0ffffffc0ffffffc0ffffffc0fffffff
    s = int.from_bytes(key[16:], 'little')
    p = (1 << 130) - 5
    acc = 0
    for i in range(0, len(message), 16):
        chunk = message[i:i + 16]
        acc = (acc + int.from_bytes(chunk + b'\x01', 'little')) * r % p
    return ((acc + s) & ((1 << 128) - 1)).to_bytes(16, 'little')


def _pad16(data):
    return bytes(-len(data) % 16)


def _mac_data(aad, ciphertext):
    return aad + _pad16(aad) + ciphertext + _pad16(ciphertext) + struct.pack('<QQ', len(aad), len(ciphertext))


def seal(key, nonce, plaintext, aad=b''):
    """ChaCha20-Poly1305: ciphertext followed by the 16-byte tag."""
    otk = chacha20(key, 0, nonce, bytes(32))
    ciphertext = chacha20(key, 1, nonce, plaintext)
    return ciphertext + poly1305(otk, _mac_data(aad, ciphertext))


def open_sealed(key, nonce, sealed, aad=b''):
    """The plaintext, or None when the tag does not match."""
    if len(sealed) < 16:
        return None
    ciphertext, tag = sealed[:-16], sealed[-16:]
    otk = chacha20(key, 0, nonce, bytes(32))
    if not hmac.compare_digest(poly1305(otk, _mac_data(aad, ciphertext)), tag):
        return None
    return chacha20(key, 1, nonce, ciphertext)


def hkdf(ikm, salt, info, length):
    prk = hmac.new(salt, ikm, hashlib.sha256).digest()
    out, block = b'', b''
    for i in range(1, -(-length // 32) + 1):
        block = hmac.new(prk, block + info + bytes([i]), hashlib.sha256).digest()
        out += block
    return out[:length]
