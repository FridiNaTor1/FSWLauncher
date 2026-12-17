// PS Vita network start for the WarriorSpy sockets: the SceNet module, the network stack's memory pool and SceNetCtl
// (connection state). The sockets themselves are the C library's BSD socket calls, which VitaSDK's newlib implements
// on sceNet (sceNetSocket / sceNetConnect / sceNetEpoll for poll, sceNetResolver for getaddrinfo).
#include "network/net_platform.h"

#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <malloc.h>
#include <mutex>

// newlib declares posix_memalign, but VitaSDK's C library does not define it; OpenSSL's aligned allocations call it.
extern "C" int posix_memalign(void** out, size_t alignment, size_t size) {
    if (!alignment || (alignment & (alignment - 1)) || alignment % sizeof(void*)) return EINVAL;
    void* p = memalign(alignment, size);
    if (!p) return ENOMEM;
    *out = p;
    return 0;
}

namespace fsw::warriorspy::net {
namespace {
// The stack's own buffers (sockets, the resolver). Two TCP connections (GP, chat), the NAT / gameplay UDP socket and
// the UPnP probes fit well inside this.
constexpr int poolSize = 1 << 20;
constexpr int alreadyStarted = int(0x80410110);     // SCE_NET_ERROR_EBUSY: someone else started SceNet
constexpr int ctlAlreadyStarted = int(0x80412102);  // SCE_NETCTL_ERROR_NOT_TERMINATED
std::mutex mutex;
bool started = false, ownsNet = false, ownsCtl = false;
void* pool = nullptr;
}

void start() {
    std::lock_guard lock(mutex);
    if (started) return;
    if (sceSysmoduleIsLoaded(SCE_SYSMODULE_NET) != SCE_SYSMODULE_LOADED) {
        const int rc = sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
        if (rc < 0) {
            std::fprintf(stderr, "Network: SceNet module %08x\n", unsigned(rc));
            throw Unavailable("Network unavailable");
        }
    }
    pool = std::malloc(poolSize);
    if (!pool) throw Unavailable("Network unavailable");
    SceNetInitParam param{pool, poolSize, 0};
    int rc = sceNetInit(&param);
    if (rc == alreadyStarted) {
        std::free(pool);
        pool = nullptr;
    } else if (rc < 0) {
        std::fprintf(stderr, "Network: sceNetInit %08x\n", unsigned(rc));
        std::free(pool);
        pool = nullptr;
        throw Unavailable("Network unavailable");
    } else {
        ownsNet = true;
    }
    rc = sceNetCtlInit();
    if (rc < 0 && rc != ctlAlreadyStarted) {
        std::fprintf(stderr, "Network: sceNetCtlInit %08x\n", unsigned(rc));
        if (ownsNet) sceNetTerm();
        std::free(pool);
        pool = nullptr;
        ownsNet = false;
        throw Unavailable("Network unavailable");
    }
    ownsCtl = rc >= 0;
    started = true;
    std::fprintf(stderr, "Network: started\n");
}

bool connected() {
    try {
        start();
    } catch (const Unavailable&) {
        return false;
    }
    int state = SCE_NETCTL_STATE_DISCONNECTED;
    const int rc = sceNetCtlInetGetState(&state);
    if (rc < 0 || state != SCE_NETCTL_STATE_CONNECTED)
        std::fprintf(stderr, "Network: not connected (%08x, state %d)\n", unsigned(rc), state);
    return rc >= 0 && state == SCE_NETCTL_STATE_CONNECTED;
}

void stop() {
    std::lock_guard lock(mutex);
    if (!started) return;
    if (ownsCtl) sceNetCtlTerm();
    if (ownsNet) sceNetTerm();
    std::free(pool);
    pool = nullptr;
    started = ownsNet = ownsCtl = false;
}
}
