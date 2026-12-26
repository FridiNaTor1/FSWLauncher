#include "network/account.h"
#include "network/socket.h"
#include "network/warriorspy.h"
#include "network/where.h"
#include "platform/sha256.h"
#include "version.h"
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/kdf.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif
#include <algorithm>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <vector>

namespace fsw::warriorspy {
namespace {
using Key = std::array<uint8_t, 32>;
constexpr std::string_view magic = "WSA1", info = "WarriorSpy account v1";
constexpr size_t tagSize = 16;

void require(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}
const unsigned char* bytes(std::string_view s) { return reinterpret_cast<const unsigned char*>(s.data()); }
std::string_view view(const Key& key) { return {reinterpret_cast<const char*>(key.data()), key.size()}; }

std::string hex(std::string_view data) {
    constexpr char digits[] = "0123456789abcdef";
    std::string out;
    for (unsigned char c : data) {
        out += digits[c >> 4];
        out += digits[c & 15];
    }
    return out;
}
std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

struct PrivateKey {
    EVP_PKEY* key = nullptr;
    Key pub{};
    PrivateKey() {
        auto* ctx = EVP_PKEY_CTX_new_id(EVP_PKEY_X25519, nullptr);
        const bool ok = ctx && EVP_PKEY_keygen_init(ctx) == 1 && EVP_PKEY_keygen(ctx, &key) == 1;
        EVP_PKEY_CTX_free(ctx);
        size_t size = pub.size();
        require(ok && EVP_PKEY_get_raw_public_key(key, pub.data(), &size) == 1 && size == 32,
                "WarriorSpy account key unavailable");
    }
    ~PrivateKey() { EVP_PKEY_free(key); }
    PrivateKey(const PrivateKey&) = delete;
    PrivateKey& operator=(const PrivateKey&) = delete;
    Key agree(const uint8_t* other) const {
        EVP_PKEY* theirs = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, nullptr, other, 32);
        require(theirs != nullptr, "Invalid WarriorSpy server key");
        Key shared{};
        size_t size = shared.size();
        auto* ctx = EVP_PKEY_CTX_new(key, nullptr);
        const bool ok = ctx && EVP_PKEY_derive_init(ctx) == 1 && EVP_PKEY_derive_set_peer(ctx, theirs) == 1 &&
                        EVP_PKEY_derive(ctx, shared.data(), &size) == 1 && size == 32;
        EVP_PKEY_CTX_free(ctx);
        EVP_PKEY_free(theirs);
        require(ok, "WarriorSpy key agreement failed");
        return shared;
    }
};

std::string sha256(std::string_view data) {
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int size = 0;
    require(EVP_Digest(data.data(), data.size(), md, &size, EVP_sha256(), nullptr) == 1 && size == 32,
            "SHA-256 unavailable");
    return {reinterpret_cast<char*>(md), size};
}

std::array<uint8_t, 12> recordNonce(uint64_t counter) {
    std::array<uint8_t, 12> iv{};
    for (int i = 0; i < 8; ++i) iv[4 + i] = uint8_t(counter >> (8 * (7 - i)));
    return iv;
}

// ChaCha20-Poly1305: sealing returns ciphertext + tag; opening returns false on a bad tag.
bool aead(bool seal, const Key& key, uint64_t counter, std::string_view aad, std::string_view in, std::string& out) {
    if (!seal && in.size() < tagSize) return false;
    const auto iv = recordNonce(counter);
    const std::string_view body = seal ? in : in.substr(0, in.size() - tagSize);
    auto* ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return false;
    int n = 0, done = 0;
    std::string result(body.size(), '\0');
    unsigned char tag[tagSize];
    if (!seal) std::memcpy(tag, in.data() + body.size(), tagSize);
    auto* dst = reinterpret_cast<unsigned char*>(result.data());
    bool ok = EVP_CipherInit_ex(ctx, EVP_chacha20_poly1305(), nullptr, nullptr, nullptr, seal) == 1 &&
              EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_IVLEN, int(iv.size()), nullptr) == 1 &&
              EVP_CipherInit_ex(ctx, nullptr, nullptr, key.data(), iv.data(), seal) == 1 &&
              (seal || EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_TAG, int(tagSize), tag) == 1) &&
              (aad.empty() || EVP_CipherUpdate(ctx, nullptr, &n, bytes(aad), int(aad.size())) == 1) &&
              (body.empty() || EVP_CipherUpdate(ctx, dst, &n, bytes(body), int(body.size())) == 1) &&
              EVP_CipherFinal_ex(ctx, dst + (body.empty() ? 0 : n), &done) == 1 &&
              (!seal || EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_GET_TAG, int(tagSize), tag) == 1);
    EVP_CIPHER_CTX_free(ctx);
    if (!ok) return false;
    out = std::move(result);
    if (seal) out.append(reinterpret_cast<char*>(tag), tagSize);
    return true;
}

std::string readExactly(Socket& socket, std::string& buffer, size_t count, Clock::time_point deadline) {
    while (buffer.size() < count) {
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
        require(ms > 0 && socket.ready(int(ms)), "WarriorSpy timed out");
        const auto chunk = socket.read();
        require(!chunk.empty(), "WarriorSpy closed the connection");
        buffer += chunk;
    }
    std::string out = buffer.substr(0, count);
    buffer.erase(0, count);
    return out;
}

void field(std::string& out, std::string_view value) {
    require(value.size() < 256, "Invalid WarriorSpy request");
    out += char(value.size());
    out += value;
}

std::mutex knownMutex;
std::map<std::string, std::string>& remembered() {
    static std::map<std::string, std::string> keys;
    return keys;
}
// knownServers: one "host key" line per server.
void loadKnown() {
    if (knownServers.empty()) return;
    std::ifstream in(knownServers);
    for (std::string host, key; in >> host >> key;) remembered().emplace(lower(host), lower(key));
}
}

std::vector<std::string> pinnedKeys(std::string_view host) {
    // The public server always has to show one of its compiled-in keys.
    std::string_view text = serverKey;
    if (lower(host) == lower(defaultHost)) {
        if (spareKey.empty()) return {lower(defaultKey)};
        return {lower(defaultKey), lower(spareKey)};
    }
    std::vector<std::string> keys;
    while (!text.empty()) {
        const size_t end = std::min(text.find(','), text.size());
        if (end) keys.push_back(lower(text.substr(0, end)));
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return keys;
}

bool acceptServerKey(std::string_view host, const Key& key) {
    const auto shown = hex(view(key));
    if (const auto pins = pinnedKeys(host); !pins.empty()) return std::find(pins.begin(), pins.end(), shown) != pins.end();
    std::lock_guard lock(knownMutex);
    static bool loaded = false;
    if (!loaded) {
        loadKnown();
        loaded = true;
    }
    const auto name = lower(host);
    const auto [it, added] = remembered().emplace(name, shown);
    if (!added) return it->second == shown;
    if (!knownServers.empty()) {
        std::ofstream out(knownServers, std::ios::app);
        out << name << ' ' << shown << '\n';
    }
    return true;
}

const std::string& clientVersion() {
    static const std::string built = FSW_VERSION_STRING;
    return clientVersionOverride.empty() ? built : clientVersionOverride;
}

std::string clientBuild() {
    const std::string commit = clientVersionOverride.empty() ? BuildCommit() : "";
    const std::string whole = clientVersion() + (commit.empty() ? "" : "+" + commit);
    return whole.size() <= 32 ? whole : clientVersion();
}

const char* clientPlatform() {
#if defined(__vita__)
    return "PS Vita";
#elif defined(__ANDROID__)
    return "Android";
#elif defined(_WIN32)
    return "Windows";
#elif defined(__APPLE__)
    return "macOS";
#else
    return "Linux";
#endif
}

const std::string& clientDevice() {
    static const std::string name = [] {
        std::string model;
#if defined(__vita__)
        const char* const other = "PS Vita";
#elif defined(__ANDROID__)
        char text[PROP_VALUE_MAX] = {};
        if (__system_property_get("ro.product.model", text) > 0) model = text;
        const char* const other = "Android device";
#elif defined(_WIN32)
        const char* const other = "Windows PC";
#elif defined(__APPLE__)
        const char* const other = "Mac";
#else
        std::ifstream in("/sys/devices/virtual/dmi/id/product_name");
        std::getline(in, model);
        // the code names of the two Steam Decks; any other machine is a PC
        model = model == "Jupiter" || model == "Galileo" ? "Steam Deck" : "";
        const char* const other = "Linux PC";
#endif
        std::erase_if(model, [](char c) { return c < ' ' || c > '~'; });
        if (model.size() > 32) model.resize(32);
        return model.empty() ? std::string(other) : model;
    }();
    return name;
}

const char* accountMessage(AccountStatus status) {
    switch (status) {
    case AccountStatus::Ok: return "";
    case AccountStatus::Denied: return "Wrong username or password.";
    case AccountStatus::Taken: return "That username is taken or looks like another one.";
    case AccountStatus::Limited: return "Too many attempts. Wait ten minutes and try again.";
    case AccountStatus::Full: return "WarriorSpy is not taking new accounts right now.";
    case AccountStatus::Disabled: return "Online play is disabled.";
    case AccountStatus::TooLarge: return "The profile is too large for WarriorSpy.";
    case AccountStatus::Empty: return "No profile is saved on WarriorSpy.";
    case AccountStatus::Suspended: return "This account is disabled.";
    case AccountStatus::UpdateRequired: return "This version of the game is too old for WarriorSpy. Update the game.";
    case AccountStatus::Implausible: return "WarriorSpy does not take this result.";
    case AccountStatus::NotCounted: return "WarriorSpy does not count results of this mission yet.";
    case AccountStatus::BadRequest: return "Invalid WarriorSpy account request";
    }
    return "WarriorSpy refused this. A newer version of the game may help.";
}

bool validNewName(std::string_view name) {
    const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    return name.size() >= 3 && name.size() <= 16 && letter(name[0]) &&
           std::all_of(name.begin(), name.end(), [&](char c) { return letter(c) || (c >= '0' && c <= '9'); });
}

namespace {
// One connection of the account channel: the server proves the key it shows, then sealed records with a 2-byte
// length; the client counts its records from 0, the server from 1 (one key per direction).
struct Channel {
    Socket socket;
    std::string buffer;
    Key outbound{}, inbound{};
    uint64_t sent = 0, received = 1;
    Clock::time_point deadline;

    // Where the account channel is by now; asks for the places first (once per run).
    static Channel open(const std::string& server, std::string_view host, std::string_view game,
                        std::chrono::seconds budget) {
        askPlaces(server, host, game);
        return Channel(endpoint(Service::Account, host, server), host, knownPlace(Service::Account, host).key, budget);
    }
    // `key`: the one the server must show; empty: those the game knows `host` by.
    Channel(const Endpoint& at, std::string_view host, const std::string& key, std::chrono::seconds budget)
        : socket(at.address, at.port, SOCK_STREAM), deadline(Clock::now() + budget) {
        PrivateKey ephemeral;
        socket.write(std::string(magic) + std::string(view(ephemeral.pub)));
        const auto hello = readExactly(socket, buffer, 64 + tagSize, deadline);
        Key serverStatic{}, serverEphemeral{};
        std::memcpy(serverStatic.data(), hello.data(), 32);
        std::memcpy(serverEphemeral.data(), hello.data() + 32, 32);
        require(key.empty() ? acceptServerKey(host, serverStatic) : key == hex(view(serverStatic)),
                "The WarriorSpy server's key does not match.");
        const auto transcript = sha256(std::string(magic) + std::string(view(ephemeral.pub)) +
                                       std::string(view(serverStatic)) + std::string(view(serverEphemeral)));
        Key first = ephemeral.agree(serverEphemeral.data()), second = ephemeral.agree(serverStatic.data());
        uint8_t ikm[64], keys[64];
        std::memcpy(ikm, first.data(), 32);
        std::memcpy(ikm + 32, second.data(), 32);
        OPENSSL_cleanse(first.data(), first.size());
        OPENSSL_cleanse(second.data(), second.size());
        size_t keySize = sizeof keys;
        auto* kdf = EVP_PKEY_CTX_new_id(EVP_PKEY_HKDF, nullptr);
        const bool derived = kdf && EVP_PKEY_derive_init(kdf) == 1 && EVP_PKEY_CTX_set_hkdf_md(kdf, EVP_sha256()) == 1 &&
            EVP_PKEY_CTX_set1_hkdf_salt(kdf, bytes(transcript), int(transcript.size())) == 1 &&
            EVP_PKEY_CTX_set1_hkdf_key(kdf, ikm, int(sizeof ikm)) == 1 &&
            EVP_PKEY_CTX_add1_hkdf_info(kdf, bytes(info), int(info.size())) == 1 &&
            EVP_PKEY_derive(kdf, keys, &keySize) == 1 && keySize == sizeof keys;
        EVP_PKEY_CTX_free(kdf);
        OPENSSL_cleanse(ikm, sizeof ikm);
        require(derived, "WarriorSpy key derivation failed");
        std::memcpy(outbound.data(), keys, 32);
        std::memcpy(inbound.data(), keys + 32, 32);
        OPENSSL_cleanse(keys, sizeof keys);
        // The server proves it holds the key shown before any password is sent.
        std::string confirmed;
        require(aead(false, inbound, 0, transcript, std::string_view(hello).substr(64), confirmed) && confirmed.empty(),
                "The WarriorSpy server could not prove its key.");
    }
    ~Channel() {
        OPENSSL_cleanse(outbound.data(), outbound.size());
        OPENSSL_cleanse(inbound.data(), inbound.size());
    }
    void send(std::string plain) {
        std::string sealed;
        const bool ok = aead(true, outbound, sent++, {}, plain, sealed);
        OPENSSL_cleanse(plain.data(), plain.size());
        require(ok && sealed.size() <= 0xffff, "WarriorSpy encryption failed");
        socket.write(std::string{char(sealed.size() >> 8), char(sealed.size() & 255)} + sealed);
    }
    std::string receive(size_t limit) {
        const auto size = readExactly(socket, buffer, 2, deadline);
        const size_t length = size_t(uint8_t(size[0])) << 8 | uint8_t(size[1]);
        require(length >= tagSize && length <= limit + tagSize, "Invalid WarriorSpy reply");
        std::string plain;
        require(aead(false, inbound, received++, {}, readExactly(socket, buffer, length, deadline), plain),
                "Invalid WarriorSpy reply");
        return plain;
    }
};

// status, then (length byte, bytes) fields
std::pair<uint8_t, std::vector<std::string>> fields(const std::string& reply) {
    require(!reply.empty(), "Invalid WarriorSpy reply");
    std::vector<std::string> values;
    for (size_t at = 1; at < reply.size();) {
        const size_t n = uint8_t(reply[at]);
        require(at + 1 + n <= reply.size(), "Invalid WarriorSpy reply");
        values.emplace_back(reply.substr(at + 1, n));
        at += 1 + n;
    }
    return {uint8_t(reply[0]), std::move(values)};
}

std::string credentialsRequest(uint8_t op, std::string_view game, std::string_view nick, std::string_view password) {
    std::string request(1, char(op));
    field(request, game);
    field(request, nick);
    field(request, password);
    return request;
}

bool digits(const std::string& s, size_t max) {
    return !s.empty() && s.size() <= max && s.find_first_not_of("0123456789") == std::string::npos;
}
// A version the server names ("0.3.1"; empty: none).
bool versionText(const std::string& s) {
    return s.size() <= 32 && s.find_first_not_of("0123456789.") == std::string::npos;
}
}

AccountReply accountRequest(const std::string& server, std::string_view host, AccountOp op,
                            std::string_view game, std::string_view nick, std::string_view password) {
    // With the version first; a server from before the version check answers BadRequest to the two extra fields.
    for (const bool versioned : {true, false}) {
        auto request = credentialsRequest(uint8_t(op), game, nick, password);
        if (versioned) {
            field(request, clientBuild());
            field(request, clientPlatform());
        }
        if (op == AccountOp::Key) field(request, clientDevice());
        Channel channel = Channel::open(server, host, game, 60s);
        channel.send(std::move(request));
        const auto [status, values] = fields(channel.receive(512));
        AccountReply result;
        require(status != uint8_t(AccountStatus::TooLarge) && status != uint8_t(AccountStatus::Empty) &&
                    (versioned || status != uint8_t(AccountStatus::UpdateRequired)), "Invalid WarriorSpy reply");
        result.status = AccountStatus(status);
        if (versioned && op != AccountOp::Key && result.status == AccountStatus::BadRequest) continue;
        if (result.status == AccountStatus::UpdateRequired) {
            require(values.size() >= 2 && versionText(values[0]) && versionText(values[1]), "Invalid WarriorSpy reply");
            result.newerVersion = values[0];
            result.minimumVersion = values[1];
            return result;
        }
        if (result.status != AccountStatus::Ok) return result;
        const size_t count = (op == AccountOp::Create ? 1u : op == AccountOp::Key ? 4u : 3u) + (versioned ? 1u : 0u);
        require(values.size() >= count && digits(values[0], 9), "Invalid WarriorSpy reply");
        if (versioned) {
            require(versionText(values[count - 1]), "Invalid WarriorSpy reply");
            result.newerVersion = values[count - 1];
        }
        result.id = std::stoi(values[0]);
        if (op != AccountOp::Create) {
            require(!values[1].empty() && values[1].size() <= 30 && values[2].size() == 32, "Invalid WarriorSpy reply");
            result.nick = values[1];
            result.ticket = values[2];
            if (op == AccountOp::Key) {
                require(values[3].size() == 32, "Invalid WarriorSpy reply");
                result.key = values[3];
            }
        }
        return result;
    }
    return {};
}

void endKey(const std::string& server, std::string_view host, std::string_view game, std::string_view key) {
    std::string request(1, char(AccountOp::EndKey));
    field(request, game);
    field(request, key);
    Channel channel = Channel::open(server, host, game, 10s);
    channel.send(std::move(request));
    channel.receive(512);
}

namespace {
std::pair<uint8_t, std::vector<std::string>> where(const std::string& server, std::string_view host, std::string_view game) {
    std::string request(1, char(AccountOp::Where));
    field(request, game);
    field(request, clientVersion());
    // This question goes where the game has always known the server to be.
    Channel channel(Endpoint{server, port(Service::Account)}, host, {}, 5s);
    channel.send(std::move(request));
    return fields(channel.receive(16384));
}
}

std::vector<std::string> placesRequest(const std::string& server, std::string_view host, std::string_view game) {
    auto [status, values] = where(server, host, game);
    if (AccountStatus(status) != AccountStatus::Ok) values.clear();
    return std::move(values);
}

bool cloudPerTitle(const std::string& server, std::string_view host, std::string_view game) {
    return AccountStatus(where(server, host, game).first) == AccountStatus::Ok;
}

// Cross-save (tools/warriorspy/server.py "cloud"): the request carries the account's credentials like LOGIN; an
// upload then streams the bundle in records of at most cloudChunk bytes and gets a final status, a download
// receives the stored bundle the same way. The SHA-256 is checked on both ends.
CloudReply cloudRequest(const std::string& server, std::string_view host, CloudOp op, std::string_view game,
                        std::string_view nick, std::string_view password, const CloudInfo& upload,
                        const std::string& data, const std::function<void(size_t, size_t)>& progress) {
    CloudInfo info = upload;
    if (op == CloudOp::Upload) {
        require(data.size() == upload.size, "Invalid cross-save upload");
        info.sha256 = sha256(data);
    }
    std::string received;
    CloudReply result = cloudRequest(server, host, op, game, nick, password, info,
        {.read = [&](uint64_t at, size_t size) { return data.substr(size_t(at), size); },
         .write = [&](std::string_view piece) { received += piece; },
         .progress = progress});
    result.data = std::move(received);
    return result;
}

CloudReply cloudRequest(const std::string& server, std::string_view host, CloudOp op, std::string_view game,
                        std::string_view nick, std::string_view password, const CloudInfo& upload, const CloudStream& stream) {
    Channel channel = Channel::open(server, host, game, 600s);
    auto request = credentialsRequest(uint8_t(op), game, nick, password);
    if (op == CloudOp::Upload) {
        require(upload.sha256.size() == 32, "Invalid cross-save upload");
        field(request, std::to_string(upload.size));
        field(request, upload.sha256);
        field(request, upload.platform);
        field(request, upload.version);
        field(request, upload.profile);
        field(request, std::to_string(upload.saved));
    }
    channel.send(std::move(request));
    const auto [status, values] = fields(channel.receive(512));
    CloudReply result;
    result.status = AccountStatus(status);
    if (result.status != AccountStatus::Ok) return result;
    auto info = [&](const std::vector<std::string>& v) {
        require(v.size() >= 7 && digits(v[0], 10) && v[1].size() == 32 && digits(v[2], 12) && digits(v[6], 12) &&
                v[3].size() <= 32 && v[4].size() <= 32 && v[5].size() <= 15, "Invalid WarriorSpy reply");
        CloudInfo out;
        out.size = std::stoull(v[0]);
        out.sha256 = v[1];
        out.uploaded = std::stoll(v[2]);
        out.platform = v[3];
        out.version = v[4];
        out.profile = v[5];
        out.saved = std::stoll(v[6]);
        return out;
    };
    switch (op) {
    case CloudOp::Info:
        require(!values.empty() && (values[0] == "0" || values[0] == "1"), "Invalid WarriorSpy reply");
        result.present = values[0] == "1";
        if (result.present) result.info = info({values.begin() + 1, values.end()});
        return result;
    case CloudOp::Delete: return result;
    case CloudOp::Upload: {
        for (uint64_t at = 0; at < upload.size;) {
            std::string piece = stream.read(at, size_t(std::min<uint64_t>(cloudChunk, upload.size - at)));
            require(!piece.empty() && piece.size() <= upload.size - at, "Invalid cross-save upload");
            at += piece.size();
            channel.send(std::move(piece));
            if (stream.progress) stream.progress(size_t(at), size_t(upload.size));
        }
        const auto [done, rest] = fields(channel.receive(512));
        result.status = AccountStatus(done);
        if (result.status == AccountStatus::Ok) result.info = info(rest), result.present = true;
        return result;
    }
    case CloudOp::Download: {
        result.info = info(values);
        result.present = true;
        require(result.info.size <= cloudMaxBytes, "Invalid WarriorSpy reply");
        fsw::Sha256 hash;
        for (uint64_t at = 0; at < result.info.size;) {
            const std::string piece = channel.receive(cloudChunk);
            at += piece.size();
            require(!piece.empty() && at <= result.info.size, "Invalid WarriorSpy reply");
            hash.update(piece.data(), piece.size());
            stream.write(piece);
            if (stream.progress) stream.progress(size_t(at), size_t(result.info.size));
        }
        std::string digest(32, '\0');
        hash.digest(reinterpret_cast<uint8_t*>(digest.data()));
        require(digest == result.info.sha256, "The cross-save download is damaged. Try again.");
        return result;
    }
    }
    return result;
}

namespace {
std::string numbers(const std::vector<int64_t>& values) {
    std::string out;
    for (const int64_t value : values) out += (out.empty() ? "" : " ") + std::to_string(value);
    return out;
}
// Text of the server; a minus only where `sign` allows it.
int64_t number(const std::string& s, bool sign = false) {
    const bool minus = sign && !s.empty() && s[0] == '-';
    require(digits(minus ? s.substr(1) : s, 18), "Invalid WarriorSpy reply");
    return std::stoll(s);
}
std::vector<int64_t> numberList(const std::string& s) {
    std::vector<int64_t> out;
    for (size_t at = 0; at < s.size();) {
        const size_t end = std::min(s.find(' ', at), s.size());
        out.push_back(number(s.substr(at, end - at)));
        at = end + 1;
    }
    return out;
}
// Refused: what every request can be refused with; the server's fields to it are not needed here.
BoardReply boardStatus(uint8_t status) {
    BoardReply reply;
    reply.status = AccountStatus(status);
    return reply;
}
}

std::string boardWitness(int account, const BoardResult& his) {
    std::string all, out;
    field(all, his.session);
    field(all, std::to_string(his.board));
    field(all, numbers(his.columns));
    field(all, numbers(his.counters));
    for (int shift = 56; shift >= 0; shift -= 8) out += char(uint64_t(account) >> shift & 255);
    return out + sha256(all).substr(0, 8);
}

BoardReply boardResult(const std::string& server, std::string_view host, std::string_view title, std::string_view nick,
                       std::string_view password, const BoardResult& result) {
    auto request = credentialsRequest(11, title, nick, password);
    field(request, clientVersion());
    field(request, clientPlatform());
    field(request, {reinterpret_cast<const char*>(result.id.data()), result.id.size()});
    field(request, std::to_string(result.board));
    field(request, numbers(result.columns));
    field(request, numbers(result.counters));
    field(request, std::to_string(result.seconds));
    field(request, result.content);
    field(request, result.session);
    field(request, result.witness);
    Channel channel = Channel::open(server, host, title, 20s);
    channel.send(std::move(request));
    const auto [status, values] = fields(channel.receive(512));
    BoardReply reply = boardStatus(status);
    if (reply.status != AccountStatus::Ok) return reply;
    require(values.size() >= 3, "Invalid WarriorSpy reply");
    reply.counted = number(values[0]) != 0;
    reply.rank = number(values[1]);
    reply.players = number(values[2]);
    return reply;
}

BoardReply boardRead(const std::string& server, std::string_view host, std::string_view title, std::string_view nick,
                     std::string_view password, uint32_t board, std::string_view view, int64_t at, int count) {
    auto request = credentialsRequest(12, title, nick, password);
    field(request, clientVersion());
    field(request, std::to_string(board));
    field(request, view);
    field(request, at ? std::to_string(at) : std::string());
    field(request, std::to_string(count));
    Channel channel = Channel::open(server, host, title, 20s);
    channel.send(std::move(request));
    const auto [status, values] = fields(channel.receive(0xffff - tagSize));
    BoardReply reply = boardStatus(status);
    if (reply.status != AccountStatus::Ok) return reply;
    require(values.size() >= 2, "Invalid WarriorSpy reply");
    reply.players = number(values[0]);
    // A newer server may add fields to a line.
    const auto size = size_t(number(values[1]));
    require(size >= 7 && size < 256 && (values.size() - 2) % size == 0 && (values.size() - 2) / size <= size_t(count),
            "Invalid WarriorSpy reply");
    for (size_t i = 2; i < values.size(); i += size) {
        BoardLine line;
        line.rank = number(values[i]);
        require(digits(values[i + 1], 9) && !values[i + 2].empty() && values[i + 2].size() <= 30, "Invalid WarriorSpy reply");
        line.account = std::stoi(values[i + 1]);
        line.name = values[i + 2];
        line.games = number(values[i + 3]);
        line.rating = number(values[i + 4], true);
        line.columns = numberList(values[i + 5]);
        line.counters = numberList(values[i + 6]);
        reply.lines.push_back(std::move(line));
    }
    return reply;
}

std::optional<News> newsRequest(const std::string& server, std::string_view host, std::string_view game) {
    // With the version and the platform, for the fields below; a server from before them answers BadRequest. Then with
    // the version alone, for the restart, and at last without: one from before the version check. One from before the
    // ticker refuses all three.
    for (int extra = 2; extra >= 0; --extra) {
        Channel channel = Channel::open(server, host, game, 10s);
        std::string request(1, char(AccountOp::News));
        field(request, game);
        if (extra > 0) field(request, clientBuild());
        if (extra > 1) field(request, clientPlatform());
        channel.send(std::move(request));
        const std::string reply = channel.receive(1024);
        require(!reply.empty(), "Invalid WarriorSpy reply");
        if (extra && AccountStatus(reply[0]) == AccountStatus::BadRequest) continue;
        if (AccountStatus(reply[0]) != AccountStatus::Ok) return std::nullopt;
        News news;
        if (!extra) {
            news.text = reply.substr(1);
            return news;
        }
        require(reply.size() >= 2 && reply.size() >= 2 + size_t(uint8_t(reply[1])), "Invalid WarriorSpy reply");
        const std::string first = reply.substr(2, uint8_t(reply[1]));
        news.text = reply.substr(2 + first.size());
        const auto seconds = [](const std::string& text) {
            require(digits(text, 7), "Invalid WarriorSpy reply");
            return std::stoi(text);
        };
        if (extra == 1) {  // the seconds until the restart, or nothing
            if (!first.empty()) news.restartSeconds = seconds(first);
            return news;
        }
        // NAME=VALUE words; later servers may have others
        std::istringstream words(first);
        for (std::string word; words >> word;) {
            if (word.starts_with("restart=")) news.restartSeconds = seconds(word.substr(8));
            else if (word.starts_with("update=")) news.updateSeconds = seconds(word.substr(7));
            else if (word.starts_with("newest=")) {
                news.newest = word.substr(7);
                require(versionText(news.newest), "Invalid WarriorSpy reply");
            }
        }
        return news;
    }
    return std::nullopt;
}

namespace {
std::mutex runAccountMutex;
std::optional<RunAccount> runAccount;
}

void rememberAccount(std::string nick, std::string password, std::string key) {
    std::lock_guard lock(runAccountMutex);
    runAccount = RunAccount{std::move(nick), std::move(password), std::move(key)};
}

std::optional<RunAccount> rememberedAccount() {
    std::lock_guard lock(runAccountMutex);
    return runAccount;
}

void forgetAccount() {
    std::lock_guard lock(runAccountMutex);
    if (runAccount) {
        OPENSSL_cleanse(runAccount->password.data(), runAccount->password.size());
        OPENSSL_cleanse(runAccount->key.data(), runAccount->key.size());
    }
    runAccount.reset();
}
}
