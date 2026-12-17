# SPDX-License-Identifier: MIT
"""Wire transforms for the PAL Peer, QR2 and master protocols."""
import base64


def permutation(key, descending=False):
    box = list(range(256))
    if descending:
        box.reverse()
    j = 0
    for i in range(256):
        j = (j + box[i] + key[i % len(key)]) & 255
        box[i], box[j] = box[j], box[i]
    return box


class ChatStream:
    def __init__(self, challenge, key):
        mixed = bytes(x ^ key[i % len(key)] for i, x in enumerate(challenge))
        self.box = permutation(mixed, True)
        self.x = self.y = 0

    def apply(self, data):
        result = bytearray()
        box = self.box
        for value in data:
            self.x = x = (self.x + 1) & 255
            self.y = y = (self.y + box[x]) & 255
            box[x], box[y] = box[y], box[x]
            result.append(value ^ box[(box[x] + box[y]) & 255])
        return bytes(result)


def response(challenge, key):
    box = permutation(key)
    x = y = 0
    data = bytearray()
    for value in challenge:
        x = (x + 1 + value) & 255
        y = (y + box[x]) & 255
        box[x], box[y] = box[y], box[x]
        data.append(value ^ box[(box[x] + box[y]) & 255])
    return base64.b64encode(data + bytes(-len(data) % 3))


def encrypt_list(seed, key, salt, data):
    seed = bytearray(seed)
    for i, octet in enumerate(salt):
        seed[(i * key[i % len(key)]) % 8] ^= seed[i % 8] ^ octet
    box = list(range(256))
    pos = index = 0
    for end in range(255, 0, -1):
        mask = (1 << end.bit_length()) - 1
        for attempt in range(12):
            index = (box[index] + seed[pos]) & 255
            pos = (pos + 1) % 8
            if not pos:
                index = (index + 8) & 255
            j = index & mask
            if attempt == 11:
                j %= end
            if j <= end:
                break
        box[end], box[j] = box[j], box[end]
    a, b, c, plain, cipher = (box[i] for i in (1, 3, 5, 7, index))
    output = bytearray()
    for value in data:
        b = (b + box[a]) & 255
        a = (a + 1) & 255
        saved = box[cipher]
        box[cipher] = box[b]
        box[b] = box[plain]
        box[plain] = box[a]
        box[a] = saved
        c = (c + box[saved]) & 255
        mask = box[box[(box[plain] + box[cipher] + box[b]) & 255]]
        cipher = value ^ mask ^ box[(box[c] + box[a]) & 255]
        plain = value
        output.append(cipher)
    return bytes(output)
