// The Vita's ad hoc mode for network/adhoc_radio.h: the system's ad hoc network
// (SceNetCheckDialog, SceNetCtl), sceNetAdhocMatching for discovery and
// joining, and a peer-to-peer datagram socket for the session.
#include "network/adhoc_radio.h"
#include "network/net_platform.h"
#include "platform/vita_platform.h"

#include <psp2/apputil.h>
#include <psp2/common_dialog.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/adhoc_matching.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/netcheck_dialog.h>
#include <psp2/sysmodule.h>
#include <psp2/system_param.h>

#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace fsw::adhoc {
namespace {
using namespace std::chrono_literals;
// Our matching context and the game's virtual port on SCE_NET_ADHOC_PORT.
constexpr SceUShort16 matchingPort = 1, gamePort = 2;
constexpr char unavailable[] = "menu.port.adhoc.Unavailable";
constexpr int addressInUse = int(0x80410130);  // SCE_NET_ERROR_EADDRINUSE

// A failed system call: logged with its code (boot.log), shown as "ad hoc unavailable".
[[noreturn]] void fail(const char* call, int rc) {
    std::fprintf(stderr, "Ad hoc: %s %08x\n", call, unsigned(rc));
    throw std::runtime_error(unavailable);
}

uint16_t swap16(uint16_t v) { return uint16_t(v << 8 | v >> 8); }
uint32_t swap32(uint32_t v) { return __builtin_bswap32(v); }
SceNetInAddr network(Address a) { return {swap32(a.ip)}; }
Address host(SceNetInAddr a) { return {swap32(a.s_addr)}; }

// The matching thread calls the handler. Keep the notices for poll().
std::mutex noticesMutex;
std::deque<Notice> notices;
void Handler(int, int type, SceNetInAddr* addr, SceSize length, void* opt) {
    Notice n{Event(type), addr ? host(*addr) : Address{}, {}};
    if (opt && length) n.opt.assign(static_cast<const char*>(opt), length);
    std::lock_guard lock(noticesMutex);
    notices.push_back(std::move(n));
}

// The peer-to-peer datagram socket on the game's virtual port
class Socket final : public Port {
public:
    Socket() {
        fd = sceNetSocket("fsw_adhoc", SCE_NET_AF_INET, SCE_NET_SOCK_DGRAM_P2P, 0);
        if (fd < 0) fail("sceNetSocket P2P", fd);
        SceNetSockaddrIn local{};
        local.sin_len = sizeof local;
        local.sin_family = SCE_NET_AF_INET;
        local.sin_port = swap16(number);
        local.sin_vport = swap16(gamePort);
        const int on = 1;
        int rc = sceNetBind(fd, reinterpret_cast<const SceNetSockaddr*>(&local), sizeof local);
        if (rc == addressInUse) {
            // Vita3K carries P2P sockets on plain UDP without virtual ports, and its matching context already holds
            // SCE_NET_ADHOC_PORT: both sides then fall back to the same fixed port (a console never gets here).
            number = SCE_NET_ADHOC_PORT + gamePort;
            local.sin_port = swap16(number);
            rc = sceNetBind(fd, reinterpret_cast<const SceNetSockaddr*>(&local), sizeof local);
            std::fprintf(stderr, "Ad hoc: game port %u (no virtual ports)\n", unsigned(number));
        }
        if (rc >= 0) rc = sceNetSetsockopt(fd, SCE_NET_SOL_SOCKET, SCE_NET_SO_NBIO, &on, sizeof on);
        if (rc < 0) {
            sceNetSocketClose(fd);
            fail("sceNetBind / NBIO", rc);
        }
    }
    ~Socket() override { sceNetSocketClose(fd); }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    void send(Address peer, std::string_view bytes) override {
        SceNetSockaddrIn to{};
        to.sin_len = sizeof to;
        to.sin_family = SCE_NET_AF_INET;
        to.sin_port = swap16(number);
        to.sin_vport = swap16(gamePort);
        to.sin_addr = network(peer);
        // A full send buffer drops the datagram: the session resends.
        sceNetSendto(fd, bytes.data(), unsigned(bytes.size()), 0, reinterpret_cast<const SceNetSockaddr*>(&to),
                     sizeof to);
    }
    bool receive(std::string& bytes, Address& from) override {
        char buffer[2048];
        SceNetSockaddrIn source{};
        unsigned size = sizeof source;
        const int n = sceNetRecvfrom(fd, buffer, sizeof buffer, SCE_NET_MSG_DONTWAIT,
                                     reinterpret_cast<SceNetSockaddr*>(&source), &size);
        if (n < 0) return false;
        bytes.assign(buffer, size_t(n));
        from = host(source.sin_addr);
        return true;
    }
private:
    int fd = -1;
    uint16_t number = SCE_NET_ADHOC_PORT;
};

class Link final : public warriorspy::DatagramPath {
public:
    explicit Link(Address peer) : peer(peer) {}
    bool ready(int ms) override {
        const auto until = Clock::now() + std::chrono::milliseconds(ms);
        while (!fetch()) {
            if (Clock::now() >= until) return false;
            sceKernelDelayThread(1000);
        }
        return true;
    }
    std::string read() override {
        if (!ready(0)) throw std::runtime_error("menu.port.adhoc.Lost");
        auto packet = std::move(queue.front());
        queue.pop_front();
        return packet;
    }
    void write(std::string_view bytes) override { socket.send(peer, bytes); }
private:
    bool fetch() {
        if (!queue.empty()) return true;
        std::string packet;
        Address from;
        while (socket.receive(packet, from))
            if (from == peer) {
                queue.push_back(std::move(packet));
                return true;
            }
        return false;
    }
    Address peer;
    Socket socket;
    std::deque<std::string> queue;
};

class Vita final : public Radio {
public:
    ~Vita() override { close(); }
    Address open() override {
        if (opened) return self;
        // SceNet and SceNetCtl are shared with the online sockets (network/vita_net.cpp; stopped at exit).
        try {
            warriorspy::net::start();
        } catch (const warriorspy::net::Unavailable&) {
            fail("network start", 0);
        }
        if (sceSysmoduleIsLoaded(SCE_SYSMODULE_NET_ADHOC_MATCHING) != SCE_SYSMODULE_LOADED)
            if (const int rc = sceSysmoduleLoadModule(SCE_SYSMODULE_NET_ADHOC_MATCHING); rc < 0)
                fail("matching module", rc);
        try {
            connectDialog();
            SceNetInAddr in{};
            if (const int rc = sceNetCtlAdhocGetInAddr(&in); rc < 0) fail("sceNetCtlAdhocGetInAddr", rc);
            self = host(in);
            static char pool[128 * 1024];
            if (const int rc = sceNetAdhocMatchingInit(sizeof pool, pool); rc < 0) fail("sceNetAdhocMatchingInit", rc);
        } catch (...) {
            sceNetCtlAdhocDisconnect();
            throw;
        }
        opened = true;
        return self;
    }
    void close() override {
        if (!opened) return;
        stop();
        sceNetAdhocMatchingTerm();
        sceNetCtlAdhocDisconnect();
        opened = false;
    }
    std::string nickname() override {
        SceAppUtilInitParam init{};
        SceAppUtilBootParam boot{};
        sceAppUtilInit(&init, &boot);  // (already initialised is fine)
        char name[SCE_SYSTEM_PARAM_USERNAME_MAXSIZE + 1]{};
        if (sceAppUtilSystemParamGetString(SCE_SYSTEM_PARAM_ID_USERNAME, reinterpret_cast<SceChar8*>(name),
                                           SCE_SYSTEM_PARAM_USERNAME_MAXSIZE) < 0)
            return {};
        return name;
    }
    void start(bool host, std::string_view hello) override {
        stop();
        {
            std::lock_guard lock(noticesMutex);
            notices.clear();
        }
        // Hello every 0.5 s, keep-alive every 0.5 s, three retries 0.2 s apart.
        id = sceNetAdhocMatchingCreate(host ? SCE_NET_ADHOC_MATCHING_MODE_PARENT : SCE_NET_ADHOC_MATCHING_MODE_CHILD,
                                       2, matchingPort, 2048, 500000, 500000, 3, 200000, Handler);
        if (id < 0) fail("sceNetAdhocMatchingCreate", id);
        std::string data(hello);
        const int rc =
            sceNetAdhocMatchingStart(id, 0x10000100, 0x4000, 0, int(data.size()), data.empty() ? nullptr : data.data());
        if (rc < 0) {
            sceNetAdhocMatchingDelete(id);
            id = -1;
            fail("sceNetAdhocMatchingStart", rc);
        }
    }
    void setHello(std::string_view hello) override {
        if (id < 0) return;
        std::string data(hello);
        sceNetAdhocMatchingSetHelloOpt(id, int(data.size()), data.data());
    }
    void stop() override {
        if (id < 0) return;
        sceNetAdhocMatchingStop(id);
        sceNetAdhocMatchingDelete(id);
        id = -1;
        outbox.clear();
        sending.reset();
    }
    void select(Address target, std::string_view opt) override {
        if (id < 0) return;
        auto addr = network(target);
        std::string data(opt);
        sceNetAdhocMatchingSelectTarget(id, &addr, int(data.size()), data.empty() ? nullptr : data.data());
    }
    void cancel(Address target, std::string_view opt) override {
        if (id < 0) return;
        auto addr = network(target);
        std::string data(opt);
        if (data.empty()) sceNetAdhocMatchingCancelTarget(id, &addr);
        else sceNetAdhocMatchingCancelTargetWithOpt(id, &addr, int(data.size()), data.data());
    }
    // SendData takes one message per member until its DATA_ACK.
    void send(Address target, std::string_view data) override {
        outbox.emplace_back(target, std::string(data));
        flush();
    }
    std::vector<Notice> poll() override {
        std::vector<Notice> out;
        {
            std::lock_guard lock(noticesMutex);
            out.assign(notices.begin(), notices.end());
            notices.clear();
        }
        for (const auto& n : out)
            if (sending && n.from == *sending &&
                (n.type == Event::DataAck || n.type == Event::DataTimeout || n.type == Event::Leave ||
                 n.type == Event::Bye || n.type == Event::Timeout || n.type == Event::Cancel))
                sending.reset();
        flush();
        return out;
    }
    std::unique_ptr<warriorspy::DatagramPath> connect(Address peer) override { return std::make_unique<Link>(peer); }
    std::unique_ptr<Port> port() override { return std::make_unique<Socket>(); }
private:
    void flush() {
        while (id >= 0 && !sending && !outbox.empty()) {
            auto& [target, data] = outbox.front();
            auto addr = network(target);
            const int rc = sceNetAdhocMatchingSendData(id, &addr, int(data.size()), data.data());
            if (rc == int(SCE_NET_ADHOC_MATCHING_ERROR_DATA_BUSY)) return;
            if (rc >= 0) sending = target;
            outbox.pop_front();
        }
    }
    // The system's ad hoc connection dialog. The display draws it while
    // the common dialog flag is set (gxm_display.cpp).
    void connectDialog() {
        SceNetCheckDialogParam param;
        sceNetCheckDialogParamInit(&param);
        param.mode = SCE_NETCHECK_DIALOG_MODE_ADHOC_CONN;
        if (const int rc = sceNetCheckDialogInit(&param); rc < 0) fail("sceNetCheckDialogInit", rc);
        vita::keyboardActive = true;
        // The player answers the dialog; give up after five minutes.
        const auto deadline = std::chrono::steady_clock::now() + 5min;
        while (sceNetCheckDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING) {
            if (std::chrono::steady_clock::now() > deadline) sceNetCheckDialogAbort();
            std::this_thread::sleep_for(16ms);
        }
        SceNetCheckDialogResult result{};
        const int rc = sceNetCheckDialogGetResult(&result);
        sceNetCheckDialogTerm();
        vita::keyboardActive = false;
        if (rc < 0) fail("sceNetCheckDialogGetResult", rc);
        if (result.result != SCE_COMMON_DIALOG_RESULT_OK) fail("ad hoc dialog result", result.result);
    }
    bool opened = false;
    Address self;
    int id = -1;
    std::deque<std::pair<Address, std::string>> outbox;
    std::optional<Address> sending;
};
}

std::unique_ptr<Radio> SystemRadio() { return std::make_unique<Vita>(); }
bool Available() { return true; }
std::shared_ptr<Medium> LoopbackMedium(uint16_t) { throw std::runtime_error("No ad hoc test stations"); }
}
