#include "network/link.h"
#include "network/upnp.h"
#include "network/way.h"
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/kdf.h>
#include <openssl/rand.h>
#include <cstring>

namespace fsw::warriorspy {
using Key = std::array<uint8_t, 32>;
struct RelayState {
    EVP_PKEY* secret = nullptr;
    Key ours{};
    bool ready = false;
    std::string token;
    Key serverKey{}, sendKey{}, receiveKey{};
    uint64_t sent = 0, highest = 0, window = 0;
    ~RelayState() { EVP_PKEY_free(secret); }
};
void RelayStateDeleter::operator()(RelayState* state) const { delete state; }

namespace {
void require(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}
void putCounter(std::string& out, uint64_t value) {
    for (int i = 7; i >= 0; --i) out += char(value >> (8 * i));
}
uint64_t counterAt(std::string_view data, size_t at) {
    uint64_t value = 0;
    for (size_t i = 0; i < 8; ++i) value = value << 8 | uint8_t(data[at + i]);
    return value;
}
RelayState& state(Link& link) {
    if (!link.relay) {
        link.relay.reset(new RelayState);
        auto* ctx = EVP_PKEY_CTX_new_id(EVP_PKEY_X25519, nullptr);
        const bool ok = ctx && EVP_PKEY_keygen_init(ctx) == 1 && EVP_PKEY_keygen(ctx, &link.relay->secret) == 1;
        EVP_PKEY_CTX_free(ctx);
        size_t size = 32;
        require(ok && EVP_PKEY_get_raw_public_key(link.relay->secret, link.relay->ours.data(), &size) == 1 &&
                size == 32, "Relay key unavailable");
    }
    return *link.relay;
}
// Both directions' payload keys from the X25519 secret (HKDF-SHA256, salted
// with the server's session token so each relay session has fresh keys).
void derive(Link& link, const uint8_t* partner) {
    auto& s = state(link);
    EVP_PKEY* theirs = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, nullptr, partner, 32);
    require(theirs != nullptr, "Invalid relay key");
    uint8_t shared[32];
    size_t sharedSize = sizeof shared;
    auto* ctx = EVP_PKEY_CTX_new(s.secret, nullptr);
    const bool agreed = ctx && EVP_PKEY_derive_init(ctx) == 1 && EVP_PKEY_derive_set_peer(ctx, theirs) == 1 &&
                        EVP_PKEY_derive(ctx, shared, &sharedSize) == 1 && sharedSize == 32;
    EVP_PKEY_CTX_free(ctx);
    EVP_PKEY_free(theirs);
    require(agreed, "Relay key agreement failed");
    uint8_t keys[64];
    size_t keySize = sizeof keys;
    const std::string info = "WarriorSpy relay " + link.game + link.cookie;
    auto* kdf = EVP_PKEY_CTX_new_id(EVP_PKEY_HKDF, nullptr);
    const bool derived = kdf && EVP_PKEY_derive_init(kdf) == 1 && EVP_PKEY_CTX_set_hkdf_md(kdf, EVP_sha256()) == 1 &&
        EVP_PKEY_CTX_set1_hkdf_salt(kdf, reinterpret_cast<const unsigned char*>(s.token.data()), int(s.token.size())) == 1 &&
        EVP_PKEY_CTX_set1_hkdf_key(kdf, shared, int(sharedSize)) == 1 &&
        EVP_PKEY_CTX_add1_hkdf_info(kdf, reinterpret_cast<const unsigned char*>(info.data()), int(info.size())) == 1 &&
        EVP_PKEY_derive(kdf, keys, &keySize) == 1 && keySize == sizeof keys;
    EVP_PKEY_CTX_free(kdf);
    OPENSSL_cleanse(shared, sizeof shared);
    require(derived, "Relay key derivation failed");
    // The first half seals the host's datagrams, the second the guest's.
    std::memcpy(s.sendKey.data(), keys + (link.hosting ? 0 : 32), 32);
    std::memcpy(s.receiveKey.data(), keys + (link.hosting ? 32 : 0), 32);
    OPENSSL_cleanse(keys, sizeof keys);
}
std::array<uint8_t, 12> nonce(bool hostSide, uint64_t counter) {
    std::array<uint8_t, 12> iv{};
    iv[0] = hostSide ? 1 : 0;
    for (int i = 0; i < 8; ++i) iv[4 + i] = uint8_t(counter >> (8 * (7 - i)));
    return iv;
}
bool aead(bool seal, const Key& key, const std::array<uint8_t, 12>& iv, std::string_view aad,
          std::string_view in, std::string& out, uint8_t* tag) {
    auto* ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return false;
    int n = 0, done = 0;
    out.assign(in.size(), '\0');
    auto* dst = reinterpret_cast<unsigned char*>(out.data());
    const auto* src = reinterpret_cast<const unsigned char*>(in.data());
    bool ok = EVP_CipherInit_ex(ctx, EVP_chacha20_poly1305(), nullptr, nullptr, nullptr, seal) == 1 &&
              EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_IVLEN, int(iv.size()), nullptr) == 1 &&
              EVP_CipherInit_ex(ctx, nullptr, nullptr, key.data(), iv.data(), seal) == 1 &&
              (seal || EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_TAG, int(relayTag), tag) == 1) &&
              EVP_CipherUpdate(ctx, nullptr, &n, reinterpret_cast<const unsigned char*>(aad.data()), int(aad.size())) == 1 &&
              (in.empty() || EVP_CipherUpdate(ctx, dst, &n, src, int(in.size())) == 1) &&
              EVP_CipherFinal_ex(ctx, dst + (in.empty() ? 0 : n), &done) == 1 &&
              (!seal || EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_GET_TAG, int(relayTag), tag) == 1);
    EVP_CIPHER_CTX_free(ctx);
    return ok;
}
// The NAT negotiation's own ping (header 7, 20 bytes). A partner that
// missed our final ping keeps pinging after we started the session.
// The last two bytes say that the sender has heard the other one, and that
// he is through with it.
bool natPing(const Link& link, std::string_view packet) {
    return packet.size() == 20 && packet.substr(0, 12) == header(7, link.cookie);
}
void send(const Socket& socket, Link& link, std::string_view payload, Clock::time_point now) {
    if (link.route == Link::Route::Relay) {
        const auto frame = relaySeal(link, payload);
        socket.sendTo(link.server, frame);
        link.relayedOut += frame.size();
    } else socket.sendTo(link.peer, payload);
    link.lastSend = now;
}
// Relay keepalives hold the session and both NAT mappings open while the
// game is quiet (menus, loading). The server forwards them as empty payloads.
void service(const Socket& socket, Link& link, Clock::time_point now) {
    if (link.requesting) {
        if (now >= link.requestDeadline) throw std::runtime_error("WarriorSpy relay unavailable");
        requestRelay(socket, link, now);
    }
    if (relayActive(link) && now - link.lastSend >= 4s) send(socket, link, {}, now);
}
}

Link::Link() = default;
Link::~Link() = default;
void destroyLink(Link* link) { delete link; }

std::string header(char type, std::string_view cookie) {
    return std::string(nnMagic) + char(2) + type + std::string(cookie);
}

bool relayActive(const Link& link) { return link.relay && link.relay->ready; }

void requestRelay(const Socket& socket, Link& link, Clock::time_point now) {
    if (relayActive(link)) return;
    if (!link.requesting) {
        link.requesting = true;
        link.requestDeadline = now + 10s;
        link.lastRequest = {};
    }
    if (link.lastRequest != Clock::time_point{} && now - link.lastRequest < 500ms) return;
    auto& s = state(link);
    auto request = header(char(RelayRequest), link.cookie) + char(link.hosting) + char(0);
    request.append(reinterpret_cast<const char*>(s.ours.data()), s.ours.size());
    socket.sendTo(link.server, request + link.game + '\0');
    link.lastRequest = now;
}

bool serverPacket(const Socket& socket, Link& link, std::string_view packet, Clock::time_point now) {
    if (packet.size() < 13 || uint8_t(packet[12]) != uint8_t(link.hosting)) return false;
    // Either packet may be longer from a later server: what follows is for later games.
    if (packet.starts_with(header(char(RelayOffer), link.cookie))) {
        requestRelay(socket, link, now);
        return true;
    }
    if (packet.size() < 85 || !packet.starts_with(header(char(RelayReady), link.cookie))) return false;
    auto& s = state(link);
    if (s.ready) return true;  // repeated reply to a repeated request
    s.token = std::string(packet.substr(13, 8));
    std::memcpy(s.serverKey.data(), packet.data() + 21, 32);
    derive(link, reinterpret_cast<const uint8_t*>(packet.data()) + 53);
    s.ready = true;
    link.requesting = false;
    link.route = Link::Route::Relay;
    link.upnp = false;
    connectedOver(true);
    for (; !link.outbox.empty(); link.outbox.pop_front()) send(socket, link, link.outbox.front(), now);
    return true;
}

std::string relaySeal(Link& link, std::string_view payload) {
    auto& s = state(link);
    require(s.ready && payload.size() <= relayLimit, "Relay datagram too large");
    std::string frame = header(char(RelayData), {}).substr(0, 8) + s.token + char(link.hosting);
    putCounter(frame, ++s.sent);
    std::string sealed;
    uint8_t tag[relayTag];
    require(aead(true, s.sendKey, nonce(link.hosting, s.sent), frame, payload, sealed, tag), "Relay seal failed");
    frame += sealed;
    frame.append(reinterpret_cast<const char*>(tag), relayTag);
    unsigned char mac[EVP_MAX_MD_SIZE];
    unsigned int macSize = 0;
    require(HMAC(EVP_sha256(), s.serverKey.data(), int(s.serverKey.size()),
                 reinterpret_cast<const unsigned char*>(frame.data()), frame.size(), mac, &macSize) != nullptr,
            "Relay MAC failed");
    frame.append(reinterpret_cast<const char*>(mac), relayMac);
    return frame;
}

std::optional<std::string> relayOpen(Link& link, std::string_view frame) {
    if (!relayActive(link) || frame.size() < relayHeader + relayTag + relayMac ||
        frame.size() > relayHeader + relayLimit + relayTag + relayMac)
        return std::nullopt;
    auto& s = *link.relay;
    const auto head = frame.substr(0, relayHeader);
    if (head.substr(0, 8) != header(char(RelayData), {}).substr(0, 8) || head.substr(8, 8) != s.token ||
        uint8_t(head[16]) != uint8_t(!link.hosting))
        return std::nullopt;
    const auto counter = counterAt(head, 17);
    // 64-datagram replay window, as reordered UDP still arrives.
    if (!counter || (counter <= s.highest && (s.highest - counter >= 64 || (s.window >> (s.highest - counter)) & 1)))
        return std::nullopt;
    const auto body = frame.substr(relayHeader, frame.size() - relayHeader - relayTag - relayMac);
    uint8_t tag[relayTag];
    std::memcpy(tag, frame.data() + relayHeader + body.size(), relayTag);
    std::string plain;
    if (!aead(false, s.receiveKey, nonce(!link.hosting, counter), head, body, plain, tag)) return std::nullopt;
    if (counter > s.highest) {
        const auto shift = counter - s.highest;
        s.window = shift >= 64 ? 1 : (s.window << shift) | 1;
        s.highest = counter;
    } else s.window |= uint64_t(1) << (s.highest - counter);
    link.relayedIn += frame.size();
    return plain;
}

void pairForTest(Link& a, Link& b) {
    auto& x = state(a);
    auto& y = state(b);
    std::string token(8, '\0');
    RAND_bytes(reinterpret_cast<unsigned char*>(token.data()), int(token.size()));
    x.token = y.token = token;
    derive(a, y.ours.data());
    derive(b, x.ours.data());
    x.ready = y.ready = true;
    a.route = b.route = Link::Route::Relay;
}

bool linkReady(const Socket& socket, Link& link, int ms) {
    const auto deadline = Clock::now() + std::chrono::milliseconds(std::max(ms, 0));
    // However many packets come that aren't the game's: they don't hold the
    // caller up for much longer than he wants to wait.
    int packets = 0;
    for (;;) {
        if (!link.inbox.empty()) return true;
        auto now = Clock::now();
        if (packets >= 64 && now >= deadline) return false;
        service(socket, link, now);
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
        if (!socket.poll(int(std::clamp<long long>(left, 0, 250)))) {
            if (Clock::now() >= deadline) return false;
            continue;
        }
        sockaddr_in from{};
        auto packet = socket.receiveFrom(from);
        ++packets;
        if (packet.empty()) continue;
        now = Clock::now();
        if (sameEndpoint(from, link.server)) {
            if (packet.size() > 8 && uint8_t(packet[7]) == RelayData) {
                auto plain = relayOpen(link, packet);
                if (plain && !plain->empty()) link.inbox.push_back(std::move(*plain));
            } else serverPacket(socket, link, packet, now);
        } else if (sameEndpoint(from, link.peer)) {
            // Direct datagrams stay valid while the partner joins the relay.
            if (natPing(link, packet)) {
                // Our answer says that we are through, and such a one gets
                // none: two in the session would send a late ping to and fro
                // for ever, as fast as they can.
                if (link.route == Link::Route::Direct && !packet[19])
                    socket.sendTo(link.peer, packet.substr(0, 18) + char(1) + char(1));
            } else link.inbox.push_back(std::move(packet));
        }
    }
}

std::string linkRead(const Socket& socket, Link& link) {
    if (link.inbox.empty() && !linkReady(socket, link, 60000)) throw std::runtime_error("WarriorSpy connection lost");
    auto packet = std::move(link.inbox.front());
    link.inbox.pop_front();
    return packet;
}

void linkWrite(const Socket& socket, Link& link, std::string_view bytes) {
    const auto now = Clock::now();
    if (link.requesting && !relayActive(link)) {
        // Joining the relay: hold the game's datagrams for the first frames.
        if (link.outbox.size() < 256) link.outbox.emplace_back(bytes);
        service(socket, link, now);
        return;
    }
    send(socket, link, bytes, now);
}

const char* linkRoute(const Link& link) {
    if (link.route == Link::Route::Relay) return "Relay";
    return link.upnp ? "UPnP" : "Direct";
}
}
