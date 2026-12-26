#include "network/browser.h"
#include "network/socket.h"
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <charconv>
#include <numeric>
#include <optional>

namespace fsw::warriorspy {
std::string nonce(size_t count) {
    std::string out(count, 0);
    if (RAND_bytes(reinterpret_cast<unsigned char*>(out.data()), int(count)) != 1)
        throw std::runtime_error("Random source unavailable");
    return out;
}

// QR2 challenge transform 0x32ae00 and zero-filled base64 groups 0x32ad00.
std::string qrResponse(std::string challenge, const std::string& key) {
    if (key.empty() || challenge.empty() || challenge.size() > 64)
        throw std::invalid_argument("Invalid QR2 challenge");
    uint8_t box[256], x = 0, y = 0;
    std::iota(box, box+256, 0);
    for (int i = 0; i < 256; ++i) {
        y += box[i] + key[i % key.size()];
        std::swap(box[i], box[y]);
    }
    y = 0;
    for (char& c : challenge) {
        x += c + 1;
        y += box[x];
        std::swap(box[x], box[y]);
        c ^= box[uint8_t(box[x] + box[y])];
    }
    while (challenge.size() % 3) challenge += '\0';
    unsigned char out[89];
    int n = EVP_EncodeBlock(out, reinterpret_cast<const unsigned char*>(challenge.data()), int(challenge.size()));
    return {reinterpret_cast<char*>(out), size_t(n)};
}

int hostPing(std::string_view column) {
    column = column.substr(0, column.find(' '));
    int ms = 0;
    const auto [end, error] = std::from_chars(column.data(), column.data() + column.size(), ms);
    return error == std::errc{} && end == column.data() + column.size() && ms > 0 && ms <= 99999 ? ms : 0;
}

namespace {
void check(bool ok) {
    if (!ok) throw std::runtime_error("Invalid WarriorSpy server list");
}

// PAL GOACryptInit 0x341188 and GOADecryptByte 0x341298. The last plaintext
// and ciphertext both feed back into the permutation for the next byte.
struct Decoder {
    uint8_t box[256], a, b, c, plain, cipher;
    Decoder(std::string seed, const std::string& key, const std::string& salt) {
        for (size_t i = 0; i < salt.size(); ++i)
            seed[(i * uint8_t(key[i % key.size()])) % 8] ^= seed[i % 8] ^ salt[i];
        std::iota(box, box+256, 0);
        uint8_t index = 0;
        int pos = 0;
        for (int i = 255; i > 0; --i) {
            int mask = 1;
            while (mask < i) mask = 2*mask + 1;
            int pick, tries = 0;
            do {
                index = box[index] + seed[pos++];
                if (pos == 8) { pos = 0; index += 8; }
                pick = index & mask;
                if (++tries >= 12) pick %= i;
            } while (pick > i);
            std::swap(box[i], box[pick]);
        }
        a = box[1]; b = box[3]; c = box[5]; plain = box[7]; cipher = box[index];
    }
    uint8_t decode(uint8_t value) {
        b += box[a++];
        auto saved = box[cipher];
        box[cipher] = box[b];
        box[b] = box[plain];
        box[plain] = box[a];
        box[a] = saved;
        c += box[saved];
        auto index = uint8_t(box[plain] + box[cipher] + box[b]);
        plain = value ^ box[box[index]] ^ box[uint8_t(box[c] + box[a])];
        cipher = value;
        return plain;
    }
};

struct Reader {
    Socket& socket;
    std::optional<Decoder> decoder;
    std::string buffer;
    size_t pos = 0, total = 0;
    Clock::time_point deadline = Clock::now() + 60s;
    explicit Reader(Socket& sock) : socket(sock) {}
    uint8_t byte() {
        if (pos == buffer.size()) {
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
            check(ms > 0 && socket.ready(int(ms)));
            buffer = socket.read();
            total += buffer.size();
            check(total <= 4*1024*1024);
            pos = 0;
        }
        uint8_t x = buffer[pos++];
        return decoder ? decoder->decode(x) : x;
    }
    uint16_t port() {
        auto hi = byte();
        return (hi << 8) | byte();
    }
    std::string take(int n) {
        std::string out;
        while (n--) out += char(byte());
        return out;
    }
    std::string string() {
        std::string out;
        while (auto x = byte()) { check(out.size() < 1024); out += char(x); }
        return out;
    }
};
}

// gsRelistGames -> piSBStartListingGames -> SBServerListConnectAndQuery 0x3437a0.
std::vector<Game> browse(Socket& master, const std::string& game, const std::string& key) {
    std::string seed = nonce(8);
    for (char& c : seed) c = char(33 + uint8_t(c) % 93);
    // FUN_003435d0 constrains each successive character's low bit.
    int parity = 0;
    for (int i = 1; i < 8; ++i) {
        parity ^= (seed[i-1] & 1) ^ (i & 1) ^ (seed[0] & 1) ^
                  (seed[0] < 'O') ^ (seed[i-1] < seed[0]);
        if ((seed[i] & 1) != parity) ++seed[i];
    }
    std::string query(9, 0);
    query[3] = 1;
    query[4] = 3;
    query += game + '\0' + game + '\0' + seed + "(groupid is null) AND (maxplayers=2)" + '\0';
    query += "\\hostname\\gamemode\\hostname\\mapname\\numplayers\\maxplayers\\ws_ping";
    query.append(4, 0);
    query += char(4);
    query[0] = char(query.size() >> 8);
    query[1] = char(query.size());
    master.write(query);
    Reader r(master);
    r.take(r.byte() ^ 0xec);
    auto salt = r.take(r.byte() ^ 0xea);
    r.decoder.emplace(seed, key, salt);
    r.take(4);
    const auto defaultPort = r.port();
    check(defaultPort != 65535);
    std::vector<std::pair<uint8_t,std::string>> fields;
    for (int i = r.byte(); i; --i) {
        auto type = r.byte();
        check(type <= 2);
        fields.emplace_back(type, r.string());
    }
    std::vector<std::string> dictionary;
    for (int i = r.byte(); i; --i) dictionary.push_back(r.string());
    std::vector<Game> games;
    for (;;) {
        auto flags = r.byte();
        auto ip = r.take(4);
        if (ip == std::string(4, char(255))) break;
        Game entry;
        char addr[INET_ADDRSTRLEN];
        check(inet_ntop(AF_INET, ip.data(), addr, sizeof addr) != nullptr);
        entry.address = addr;
        entry.port = flags & 16 ? r.port() : defaultPort;
        ipv4Address(entry.address, entry.port);
        // SBServerGetPrivateInetAddress / GetPrivateQueryPort: the host's
        // LAN endpoint when it differs from the public one (flags 2, 32).
        entry.privateAddress = entry.address;
        entry.privatePort = entry.port;
        if (flags & 2) {
            auto lan = r.take(4);
            check(inet_ntop(AF_INET, lan.data(), addr, sizeof addr) != nullptr);
            entry.privateAddress = addr;
            entry.hasPrivate = true;
        }
        if (flags & 32) entry.privatePort = r.port();
        ipv4Address(entry.privateAddress, entry.privatePort);
        if (flags & 8) r.take(4);
        auto set = [&](const std::string& name, const std::string& value) {
            if (name == "hostname") entry.name = value;
            if (name == "mapname") entry.map = value;
            if (name == "numplayers") entry.players = std::stoi(value);
            if (name == "maxplayers") entry.capacity = std::stoi(value);
            if (name == "ws_ping") entry.hostPing = hostPing(value);
        };
        if (flags & 64) for (const auto& [type,name] : fields) {
            if (type) set(name, std::to_string(type == 1 ? r.byte() : r.port()));
            else {
                auto index = r.byte();
                check(index == 255 || index < dictionary.size());
                set(name, index == 255 ? r.string() : dictionary[index]);
            }
        }
        if (flags & 128) for (;;) {
            auto name = r.string();
            if (name.empty()) break;
            set(name, r.string());
        }
        size_t field = 0;
        for (int i = 0; i < 3 && field != entry.map.npos; ++i) {
            field = entry.map.find(',', field);
            if (field != entry.map.npos) ++field;
        }
        entry.passwordRequired = field != entry.map.npos && entry.map.compare(field, 2, "1,") == 0;
        games.push_back(std::move(entry));
    }
    return games;
}
}
