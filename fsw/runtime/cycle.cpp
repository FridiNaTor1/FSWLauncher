// Developer-only mission lifetime probe. Share the deployment sequence
// and shell callbacks across backends. Each backend tracks its own allocations.
#include "dev_switch.h"
#include "mmi/controller.h"
#include <vector>
#include <string>
#include <cstdio>
#include <algorithm>
#ifdef __vita__
#include <malloc.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include "zero/input.h"
#include <cstring>
#include <map>

// Keep independent counts. Vita3K 4154 subtracts the descriptor size
// rather than the mapped size on release in ksceKernelFreeMemBlock.
namespace {
struct Pool {
    unsigned live = 0, peak = 0;
};
Pool user, cdram;
struct Block { Pool* pool; unsigned bytes; };
std::map<SceUID, Block> blocks;
unsigned peakHeap;
bool tracking;
}
extern "C" {
// Newlib high-water mark includes transient allocations between VBlanks.
extern unsigned __malloc_max_sbrked_mem;
SceUID __real_sceKernelAllocMemBlock(const char*, SceKernelMemBlockType, SceSize, SceKernelAllocMemBlockOpt*);
SceUID __wrap_sceKernelAllocMemBlock(const char* name, SceKernelMemBlockType type, SceSize bytes, SceKernelAllocMemBlockOpt* opt) {
    SceUID id = __real_sceKernelAllocMemBlock(name, type, bytes, opt);
    if (tracking && id >= 0 && name && !std::strncmp(name, "FSW ", 4)) {
        auto& pool = type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW ? cdram : user;
        pool.live += bytes;
        pool.peak = std::max(pool.peak, pool.live);
        blocks.emplace(id, Block{&pool, bytes});
    }
    return id;
}
int __real_sceKernelFreeMemBlock(SceUID);
int __wrap_sceKernelFreeMemBlock(SceUID id) {
    int rc = __real_sceKernelFreeMemBlock(id);
    if (rc >= 0 && tracking) {
        auto it = blocks.find(id);
        if (it != blocks.end()) {
            it->second.pool->live -= it->second.bytes;
            blocks.erase(it);
        }
    }
    return rc;
}
}

#else
#include "platform/vk_display.h"
#include <cstring>
#include "game/inven.h"
#include "game/objects.h"
#include "game/weapon.h"
#endif
#include "main/cycle.h"
#include "main/content.h"
#include "network/handshake.h"
#include "network/peer.h"
#include "network/adhoc.h"
#include "network/lan.h"
#include "network/turns.h"
#include "network/session.h"
#include "game/objects.h"
#include <thread>
#include "main/level.h"
#include "main/mission_handler.h"
#include "main/settings.h"
#include "game/ai.h"
#include "managers/random_manager.h"
#include "game/physics.h"
#include "game/players.h"
#include "game/scene_manager.h"
#include "interface/crc.h"
#include "mmi/audio.h"
#include "mmi/system.h"
#include "audio/mixer.h"
#include "script/checkpoint.h"
#include "ui/multiplayer.h"
#include "ui/profile.h"
#include "script/script_manager.h"
#include "script/training.h"
#include "ui/shell.h"
#include "ui/ui_menu.h"
#include "render/display_list.h"
#ifndef __vita__
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#ifdef FSW_CYCLER_COUNTS  // Linux; elsewhere it only plays with other machines
#include <malloc.h>
#include <vulkan/vulkan.h>
extern "C" {
#include <libavcodec/avcodec.h>
}

namespace {
enum Category { Other, Texture, Target, Mesh, Upload, CategoryCount };
struct Allocation { VkDeviceSize size; Category category; };
std::map<VkDeviceMemory, Allocation> allocations;
std::map<VkBuffer, Category> bufferUse;
std::map<VkImage, Category> imageUse;

void track(VkImage image, const VkImageCreateInfo& info) {
    imageUse[image] = info.usage & (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT)
        ? Target : Texture;
}
void track(VkBuffer buffer, const VkBufferCreateInfo& info) {
    // (the shared mesh buffers are copied from as well, when they grow)
    bufferUse[buffer] = info.usage & VK_BUFFER_USAGE_TRANSFER_DST_BIT ? Mesh :
        info.usage & VK_BUFFER_USAGE_TRANSFER_SRC_BIT ? Upload : Other;
}
void track(VkDescriptorPool, const VkDescriptorPoolCreateInfo&) {}
void forget(VkImage image) { imageUse.erase(image); }
void forget(VkBuffer buffer) { bufferUse.erase(buffer); }
void forget(VkDescriptorPool) {}
int buffers, images, pools, pipelines;
std::atomic<int> decoders;
}
extern "C" {
VkResult __real_vkAllocateMemory(VkDevice, const VkMemoryAllocateInfo*, const VkAllocationCallbacks*, VkDeviceMemory*);
VkResult __wrap_vkAllocateMemory(VkDevice d, const VkMemoryAllocateInfo* i, const VkAllocationCallbacks* a, VkDeviceMemory* m) {
    auto result = __real_vkAllocateMemory(d, i, a, m);
    if (result == VK_SUCCESS) allocations[*m] = {i->allocationSize, Other};
    return result;
}
void __real_vkFreeMemory(VkDevice, VkDeviceMemory, const VkAllocationCallbacks*);
void __wrap_vkFreeMemory(VkDevice d, VkDeviceMemory m, const VkAllocationCallbacks* a) {
    allocations.erase(m);
    __real_vkFreeMemory(d, m, a);
}
VkResult __real_vkBindImageMemory(VkDevice, VkImage, VkDeviceMemory, VkDeviceSize);
VkResult __wrap_vkBindImageMemory(VkDevice d, VkImage image, VkDeviceMemory m, VkDeviceSize offset) {
    auto result = __real_vkBindImageMemory(d, image, m, offset);
    if (result == VK_SUCCESS) allocations.at(m).category = imageUse.at(image);
    return result;
}
VkResult __real_vkBindBufferMemory(VkDevice, VkBuffer, VkDeviceMemory, VkDeviceSize);
VkResult __wrap_vkBindBufferMemory(VkDevice d, VkBuffer b, VkDeviceMemory m, VkDeviceSize offset) {
    auto result = __real_vkBindBufferMemory(d, b, m, offset);
    if (result == VK_SUCCESS) allocations.at(m).category = bufferUse.at(b);
    return result;
}
#define TRACK(type, count) \
VkResult __real_vkCreate##type(VkDevice, const Vk##type##CreateInfo*, const VkAllocationCallbacks*, Vk##type*); \
VkResult __wrap_vkCreate##type(VkDevice d, const Vk##type##CreateInfo* i, const VkAllocationCallbacks* a, Vk##type* p) { \
    auto result = __real_vkCreate##type(d, i, a, p); \
    if (result == VK_SUCCESS) { ++count; track(*p, *i); } \
    return result; \
} \
void __real_vkDestroy##type(VkDevice, Vk##type, const VkAllocationCallbacks*); \
void __wrap_vkDestroy##type(VkDevice d, Vk##type p, const VkAllocationCallbacks* a) { \
    if (p) { --count; forget(p); } \
    __real_vkDestroy##type(d, p, a); \
}
TRACK(Buffer, buffers)
TRACK(Image, images)
TRACK(DescriptorPool, pools)
#undef TRACK
VkResult __real_vkCreateGraphicsPipelines(VkDevice, VkPipelineCache, uint32_t, const VkGraphicsPipelineCreateInfo*,
                                          const VkAllocationCallbacks*, VkPipeline*);
VkResult __wrap_vkCreateGraphicsPipelines(VkDevice d, VkPipelineCache c, uint32_t n, const VkGraphicsPipelineCreateInfo* i,
                                          const VkAllocationCallbacks* a, VkPipeline* p) {
    auto result = __real_vkCreateGraphicsPipelines(d, c, n, i, a, p);
    for (uint32_t j = 0; j < n; ++j) if (p[j]) ++pipelines;
    return result;
}
void __real_vkDestroyPipeline(VkDevice, VkPipeline, const VkAllocationCallbacks*);
void __wrap_vkDestroyPipeline(VkDevice d, VkPipeline p, const VkAllocationCallbacks* a) {
    if (p) --pipelines;
    __real_vkDestroyPipeline(d, p, a);
}
AVCodecContext* __real_avcodec_alloc_context3(const AVCodec*);
AVCodecContext* __wrap_avcodec_alloc_context3(const AVCodec* codec) {
    auto* context = __real_avcodec_alloc_context3(codec);
    if (context && context->codec_type == AVMEDIA_TYPE_VIDEO) ++decoders;
    return context;
}
void __real_avcodec_free_context(AVCodecContext**);
void __wrap_avcodec_free_context(AVCodecContext** p) {
    if (p && *p && (*p)->codec_type == AVMEDIA_TYPE_VIDEO) --decoders;
    __real_avcodec_free_context(p);
}
}
#endif

#endif

namespace fsw::cycle {
namespace {
#ifndef __vita__
std::ofstream out;
#endif
enum Action { Retreat, Fail, Save, Continue, Win };
struct Step { int pass, level; Action action; };
std::vector<Step> steps;
size_t index;
bool complete, split, online;
int passes;
int sampleTick = 5;
int onlineTick = 30;  // online: the retreat tick (FSW_DEV_CYCLE_TICK / the Vita's cycle=host:<level>:<tick>)
std::string mode;

#ifdef __vita__
bool sample(int pass, const char* action) {
    SceKernelFreeMemorySizeInfo memory{};
    memory.size = sizeof memory;
    const int status = sceKernelGetFreeMemorySize(&memory);
    const auto heap = mallinfo();
    // Close each record so a host can capture the matching scanout
    // while the guest is still running.
    auto* file = std::fopen("ux0:data/FSW/cycle.csv", !index && pass == 0 ? "w" : "a");
    if (!file) return false;
    const int written = std::fprintf(file, "%u,%d,%s,%s,%u,%u,%u,%u,%u,%u,%u,%u,%d,%d\n",
                 unsigned(index), pass, CSettings::Get()->pakPath, action, unsigned(MMI::BOLTVBlankCount),
                 unsigned(heap.uordblks), peakHeap, unsigned(heap.arena), user.live, user.peak, cdram.live, cdram.peak,
                 memory.size_user, memory.size_cdram);
    if (std::fclose(file) || written < 0) return false;
    user.peak = user.live;
    cdram.peak = cdram.live;
    peakHeap = 0;
    std::fprintf(stderr, "cycle %u %d %s %s %u heap %u arena %u status %d user %d cdram %d arenaMax %u\n",
                 unsigned(index), pass, CSettings::Get()->pakPath, action, unsigned(MMI::BOLTVBlankCount),
                 unsigned(heap.uordblks), unsigned(heap.arena), status, memory.size_user, memory.size_cdram, __malloc_max_sbrked_mem);
    return true;
}
#elif !defined(FSW_CYCLER_COUNTS)
bool sample(int pass, const char* action) {
    out << pass << ',' << CSettings::Get()->pakPath << ',' << action << std::endl;
    return out.good();
}
#else
bool sample(int pass, const char* action) {
    long rss = -1, pss = -1;
    // File-backed RSS only. Private allocations made by the driver are
    // anonymous and cannot be attributed from the mapping name.
    long program = 0, libraries = 0, driver = 0;
    long* mapped = nullptr;
    const auto executable = std::filesystem::read_symlink("/proc/self/exe").string();
    std::ifstream rollup("/proc/self/smaps");
    rss = pss = 0;
    for (std::string line; std::getline(rollup, line);) {
        if (line.starts_with("Rss:")) {
            const long kb = std::stol(line.substr(4));
            if (mapped) *mapped += kb;
            rss += kb;
        } else if (line.starts_with("Pss:")) {
            pss += std::stol(line.substr(4));
        } else if (line.find('-') < line.find(' ')) {
            if (line.ends_with(executable)) mapped = &program;
            else if (line.find("libvulkan_") != line.npos || line.find("/dev/dri/") != line.npos) mapped = &driver;
            else if (line.find(".so") != line.npos) mapped = &libraries;
            else mapped = nullptr;
        }
    }
    rollup.close();
    using Iter = std::filesystem::directory_iterator;
    const auto fd = std::distance(Iter("/proc/self/fd"), Iter()) - 1;
    const auto threads = std::distance(Iter("/proc/self/task"), Iter());
    uint64_t bytes = 0;
    uint64_t totals[CategoryCount]{};
    for (auto& [memory, allocation] : allocations) {
        bytes += allocation.size;
        totals[allocation.category] += allocation.size;
    }
    auto* level = CurrentLevel();
    int voices = 0, streams = 0;
    for (int i = 0; i < audio::Mixer::kVoices; ++i) {
        auto& v = MMI::VoiceAt(i);
        if (v.status) {
            ++voices;
            if (v.flags & 2) ++streams;
        }
    }
    auto heap = mallinfo2();
    out << pass << ',' << CSettings::Get()->pakPath << ',' << action << ',' << rss << ',' << pss
        << ',' << heap.uordblks + heap.hblkhd << ',' << heap.arena << ',' << bytes << ',' << allocations.size()
        << ',' << buffers << ',' << images << ',' << pools << ',' << pipelines << ',' << fd << ',' << threads
        << ',' << voices << ',' << streams << ',' << decoders << ',' << game::CHavokManager::Get()->Bodies().size()
        << ',' << game::CAIManager::Get()->AllSoldiers().size() << ',' << game::CSceneManager::Get()->Objects().size()
        << ',' << render::Textures().residentBytes() << ',' << render::Meshes().residentBytes()
        << ',' << MMI::LoadedSampleBytes() << ',' << (level ? level->pak.MainSize() : 0)
        << ',' << (level ? level->pak.TextureBlockSize() : 0)
        << ',' << totals[Texture] << ',' << totals[Target] << ',' << totals[Mesh] << ',' << totals[Upload]
        << ',' << totals[Other] << ',' << heap.fordblks << ',' << heap.hblkhd
        << ',' << program << ',' << libraries << ',' << driver << std::endl;
    return out.good();
}

#endif

// Use temporary identities on the private loopback service. Rejoin for
// each chapter to include lobby socket and session teardown in the sweep.
// adhoc-host / adhoc-guest: the same over the ad hoc stack's loopback
// stations (network/adhoc.h; the Vita: the system's ad hoc network). The lobby stays for the mission, as the
// menus' session does. lan-host / lan-guest: the LAN service (network/lan.h, broadcast discovery, no server).
std::unique_ptr<coop::Lobby> adhocLobby;
// the menus' ",cv=" content field (online_menu host()), so a menu guest can join a cycler host
std::string ContentField(uint32_t crc) {
    const auto version = fsw::MissionContentVersion(InvertCRC(crc));
    return version ? ",cv=" + std::to_string(*version) : std::string{};
}

// match: the room without its gameplay fields (the guest's search); hosted: the full room name (the host)
std::unique_ptr<warriorspy::Socket> adhocConnect(const std::string& match, const std::string& hosted) {
    const bool host = !hosted.empty();
    const auto& map = match;
    using namespace std::chrono_literals;
    adhocLobby.reset();
    if (mode.starts_with("lan")) adhocLobby = std::make_unique<lan::Lobby>();
    else
#ifdef __vita__
    adhocLobby = std::make_unique<adhoc::Lobby>(adhoc::SystemRadio());  // two handhelds (or two Vita3K)
#else
    adhocLobby = std::make_unique<adhoc::Lobby>(adhoc::MockRadio(adhoc::LoopbackMedium(), host ? "ALPHA" : "BRAVO"));
#endif
    auto& lobby = *adhocLobby;
    lobby.login(mode.starts_with("lan") ? (host ? "ALPHA" : "BRAVO") : "", {});
    if (host) lobby.hostGame(hosted);
    // (a real handheld boots far slower than the desktop: the same 240 s as the WarriorSpy cycler)
    const auto deadline = coop::Handshake::Clock::now() + 240s;
    while (lobby.players().size() != 2 || !lobby.allReady()) {
        if (coop::Handshake::Clock::now() > deadline) throw std::runtime_error("local partner timeout");
        if (!host && !lobby.inRoom())
            for (const auto& game : lobby.list())
                if (::ui::WithoutGameplay(game.map) == map && game.players == 1) {
                    lobby.join(game);
                    ::ui::TakeRoomGameplay(game.map);
                    break;
                }
        lobby.poll();
        if (lobby.players().size() == 2 && !lobby.ready(lobby.nickname())) lobby.setReady(true);
        std::this_thread::sleep_for(20ms);
    }
    return lobby.negotiate();
}

bool connect(uint32_t crc) try {
    using namespace std::chrono_literals;
    using Hand = coop::Handshake;
    const bool host = mode == "host" || mode == "adhoc-host" || mode == "lan-host";
    if (mode.starts_with("adhoc") || mode.starts_with("lan")) {
        // the host's gameplay options in the room, taken by the guest as the menus' session does
        const auto map = std::to_string(int32_t(crc)) + ",0,1,0,cycle" + (host ? ::ui::GameplayField() : "") +
                         ContentField(crc);
        auto link = adhocConnect(::ui::WithoutGameplay(map), host ? map : std::string{});
        Hand handshake(host);
        handshake.begin(*link, Hand::Clock::now());
        const auto deadline = Hand::Clock::now() + 6s;
        while (handshake.phase() != Hand::Phase::Loading) {
            if (Hand::Clock::now() > deadline) return false;
            if (link->ready(10)) handshake.receive(*link, link->read(), Hand::Clock::now());
            handshake.update(*link, Hand::Clock::now());
        }
        coop::Start({std::move(link), host, crc, 1}, std::move(handshake), host ? u"Bravo" : u"Alpha");
        return true;
    }
    warriorspy::Peer peer(warriorspy::titleKey, warriorspy::host);  // fsw.ini [warriorspy] host
    // FSW_DEV_ACCOUNT: a file of "nick password" lines (FSW_DEV_ACCOUNT_LINE picks one, from 1) to sign in with a
    // real account instead of a temporary guest; FSW_DEV_ACCOUNT_REMOVE=1 deletes the file once read (the Vita's
    // uploaded copy). Only the nick is logged.
    std::string nick, password;
    if (const char* file = fsw::DevSwitch("FSW_DEV_ACCOUNT"); file && *file) {
        const char* pick = fsw::DevSwitch("FSW_DEV_ACCOUNT_LINE");
        int wanted = pick ? std::atoi(pick) : 1;
        if (std::FILE* in = std::fopen(file, "rb")) {
            char line[256];
            while (std::fgets(line, sizeof line, in)) {
                if (--wanted) continue;
                std::string text(line);
                while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) text.pop_back();
                const auto space = text.find(' ');
                if (space != text.npos) nick = text.substr(0, space), password = text.substr(space + 1);
                break;
            }
            std::fclose(in);
            std::memset(line, 0, sizeof line);
        }
        if (const char* remove = fsw::DevSwitch("FSW_DEV_ACCOUNT_REMOVE"); remove && *remove == '1') std::remove(file);
        if (nick.empty() || password.empty()) {
            std::fprintf(stderr, "cycle session: no account in FSW_DEV_ACCOUNT\n");
            return false;
        }
    }
    peer.login(nick, password);
    std::fill(password.begin(), password.end(), '\0');
    std::fprintf(stderr, "cycle session signed in as %s\n", nick.empty() ? "a guest" : nick.c_str());
    const auto map = std::to_string(int32_t(crc)) + ",0,1,0,cycle" + (host ? ::ui::GameplayField() : "") +
                     ContentField(crc);
    if (host) peer.hostGame(map);
    std::string listed = "-";
    auto deadline = Hand::Clock::now() + 240s;  // (the partner may still be booting: an emulator takes a while)
    while (peer.players().size() != 2) {
        if (Hand::Clock::now() > deadline) {
            std::fprintf(stderr, "cycle session: no partner (%s, %u players, in room %d, listed %s)\n", mode.c_str(),
                         unsigned(peer.players().size()), int(peer.inRoom()), listed.c_str());
            return false;
        }
        if (!host && !peer.inRoom()) {
            const auto games = peer.list();
            listed = std::to_string(games.size()) + (games.empty() ? "" : " " + games[0].map + "/" +
                                                     std::to_string(games[0].players));
            for (const auto& game : games) {
                if (::ui::WithoutGameplay(game.map) == map && game.players == 1) {
                    peer.join(game);
                    ::ui::TakeRoomGameplay(game.map);
                    break;
                }
            }
        }
        peer.poll();
        std::this_thread::sleep_for(20ms);
    }
    auto socket = peer.negotiate();
    std::fprintf(stderr, "cycle session route %s\n", socket->route());
    Hand handshake(host);
    handshake.begin(*socket, Hand::Clock::now());
    deadline = Hand::Clock::now() + 6s;
    while (handshake.phase() != Hand::Phase::Loading) {
        if (Hand::Clock::now() > deadline) {
            std::fprintf(stderr, "cycle session: handshake timeout\n");
            return false;
        }
        if (socket->ready(10)) handshake.receive(*socket, socket->read(), Hand::Clock::now());
        handshake.update(*socket, Hand::Clock::now());
    }
    coop::Start({std::move(socket), host, crc, 1}, std::move(handshake), host ? u"Bravo" : u"Alpha");
    return true;
} catch (const std::exception& error) {
    std::fprintf(stderr, "cycle session failed: %s\n", error.what());
    return false;
}


#ifndef __vita__
void uiSteps(int tick);
#endif
bool menu() {
#ifndef __vita__
    if (mode=="menus") {
        static int tick=0;
        scriptedMenus=true;
        uiSteps(++tick);
        return true;
    }
#endif
#ifdef __vita__
    if (MenuWarmup()) {
        static int ticks;
        if (++ticks < sampleTick) return true;
    }
#endif
    if (steps.empty()) {
        const int count = int(std::min(13u, CUIMissionDataManager::Get()->Count()));
        if (count < 11) return false;
        for (int pass = 1; pass <= passes; ++pass) {
            if (mode == "repeat") {
                steps.push_back({pass, 0, Retreat});
                continue;
            }
            if (!split && !online) {
                for (int i = -5; i < (mode == "short" ? -4 : 0); ++i) steps.push_back({pass, i, Retreat});
                steps.push_back({pass, 0, Fail});
                steps.push_back({pass, 0, Save});
                steps.push_back({pass, 0, Continue});
            }
            const int end = mode == "all" ? count : 3;
            for (int i = split || online ? 0 : 1; i < end; ++i)
                steps.push_back({pass, i, i + 1 == end ? Win : Retreat});
        }
    }
    scriptedMenus = false;
    if (!sample(index ? steps[index - 1].pass : 0, "menu")) return false;
#ifdef __vita__
    if (MenuWarmup()) sceKernelDelayThread(1000000);
#endif
    if (index == steps.size()) {
        complete = true;
        return false;
    }
    const auto step = steps[index];
    if (online && !connect(CUIMissionDataManager::Get()->At(step.level).crc)) return false;
#ifndef __vita__
    if (split) coop::Configure(coop::Mode::Split);
#endif
    Deploy(step.level < 0 ? step.level + 5 : -1, unsigned(std::max(step.level, 0)), step.action == Continue);
    return true;
}

// The checkpoint a retry of this chapter loads (ReloadFailedMission): Kilo in the first chapter, Oscar after it.
// The chapters' own resumes read that kind (ResumeCheckpoint); a Kilo save in a later chapter is read by none of
// them and shows LoadFail.
Checkpoint ChapterCheckpoint() {
    return CSettings::Get()->missionIndex1000 ? Checkpoint::Oscar : Checkpoint::Kilo;
}

#ifndef __vita__
std::vector<int> listed(const char* name) {
    std::vector<int> r;
    if (const char* v = fsw::DevSwitch(name))
        for (const char* p = v; *p;) {
            r.push_back(std::atoi(p));
            while (*p && *p != ',') ++p;
            if (*p) ++p;
        }
    return r;
}

// FSW_DEV_WATCH=<unit>,...: every FSW_DEV_WATCH_EVERY ticks (50) the units' state (behaviour, weapons and clips,
// inventory, idle, hostile mask, +0x98 bit 17, down state, position)
void watch(int tick) {
    const char* names = fsw::DevSwitch("FSW_DEV_WATCH");
    const char* every = fsw::DevSwitch("FSW_DEV_WATCH_EVERY");
    const int period = every ? std::max(1, std::atoi(every)) : 50;
    if (!names || tick % period) return;
    for (auto* actor : game::CAIManager::Get()->AllSoldiers()) {
        if (!actor->body || !std::strstr(names, InvertCRC(actor->name) ? InvertCRC(actor->name) : "\x01")) continue;
        const auto* s = actor->human;
        const auto type = [](const game::CWeapon* w) { return w ? w->typeCrc : 0u; };
        const auto clip = [](const game::CWeapon* w) { return w ? w->clip : -1; };
        const auto& p = actor->body->curPos;
        std::fprintf(stderr, "watch t%d v%u %s beh=%08x down=%d pos=%.2f,%.2f,%.2f mask=%u b17=%d",
                     tick, unsigned(MMI::BOLTVBlankCount), InvertCRC(actor->name),
                     script::CScriptManager::Get()->CurrentBehavior(actor->name), int(actor->IsDeadOrKnockedOut()),
                     p.x, p.y, p.z, unsigned(actor->hostileSides), int((actor->flags98 >> 17) & 1));
        if (s) {
            std::fprintf(stderr, " idle=%d w0=%08x/%d w1=%08x/%d hol=%08x/%d inv=", s->GetIdlePosture(),
                         type(s->weapons[0]), clip(s->weapons[0]), type(s->weapons[1]), clip(s->weapons[1]),
                         type(s->holstered), clip(s->holstered));
            for (int i = 0; i < 8; ++i)
                std::fprintf(stderr, "%d%s", s->GetInven() ? s->GetInven()->GetQuantity(i) : -1, i < 7 ? "," : "");
        }
        std::fprintf(stderr, "\n");
    }
}

// FSW_DEV_UI=<tick>:<action>,...: menu steps of an online test. An action
// is a CSV function name (the functional button / menu helper switches),
// BOX1 / BOX2 (the message box buttons), EDIT (the replay name's A), LIST
// (the replay list's A), A:<control> (its A) or STEP:<selector> (right).
void uiSteps(int tick) {
    static int done = -1;
    const char* steps = fsw::DevSwitch("FSW_DEV_UI");
    if (!steps || done == tick) return;
    done = tick;
    for (const char* p = steps; *p;) {
        const int at = std::atoi(p);
        const char* colon = std::strchr(p, ':');
        if (!colon) break;
        const char* end = std::strchr(colon, ',');
        const std::string action(colon + 1, end ? end : colon + std::strlen(colon));
        p = end ? end + 1 : colon + std::strlen(colon);
        if (at != tick) continue;
        scriptedMenus = true;
        const auto crc = CalcStrCRC(action.c_str());
        auto callback = [](const char* control) {
            auto* c = MenuManager()->FindControl(CalcStrCRC(control));
            if (c && c->cbA.fn) c->cbA.fn();
        };
        if (action == "BOX1") UIMB_Button1Pressed();
        else if (action == "BOX2") UIMB_Button2Pressed();
        else if (action == "EDIT") callback("ReplayEditText");
        else if (action == "LIST") callback("ReplayListButton");
        else if (action.starts_with("A:")) callback(action.c_str() + 2);
        else if (action.starts_with("STEP:")) {
            if (auto* c = dynamic_cast<CUISelectorControl*>(MenuManager()->FindControl(CalcStrCRC(action.c_str() + 5))))
                c->Step(1);
        }
        else if (!CallFunctionalButton(crc, nullptr)) CallMenuHelper(crc);
        const auto menu = MenuManager()->GetCurrentMenuCRC();
        std::fprintf(stderr, "cycle ui t%d %s -> %s\n", tick, action.c_str(),
                     InvertCRC(menu) ? InvertCRC(menu) : "?");
    }
}

void probe(int tick) {
    watch(tick);
    uiSteps(tick);
    // FSW_DEV_DESYNC=<tick>: one extra AI random draw on this instance only, so
    // the co-op game hash (CRandomManager::HashState) differs from its peer's.
    static int desynced = -1;
    if (const char* at = fsw::DevSwitch("FSW_DEV_DESYNC"); at && online && tick == std::atoi(at) && desynced != tick) {
        desynced = tick;
        CRandomManager::Get()->GetAIRand()->GetRand();
        std::fprintf(stderr, "cycle desync at tick %d\n", tick);
    }
    if (online) {
        const char* dir = fsw::DevSwitch("FSW_DEV_CYCLE_SHOTS");
        for (const int at : listed("FSW_DEV_CYCLE_SHOT_TICKS"))
            if (dir && at == tick) vk::screenshot(std::filesystem::path(dir) / ("t" + std::to_string(tick) + ".png"));
    }
    if (mode != "level" && mode != "levelsave") return;
    // levelsave: the save is the chapter's own kind (ChapterCheckpoint), so a mission script that resumes it
    // (Chapter 1's Kilo, Chapter1_2, the Oscar cinematics) restores it as for a player. In a chapter whose scripts do
    // not, the loaded run restores it at its first tick and takes the deployment request with it, so no script
    // activated later in the mission resumes it a second time.
    if (mode == "levelsave" && index == 1 && tick == 1 && MissionHandler::ReplayStart().empty()) {
        ConsumeCheckpointDeployment();
        const auto point = ChapterCheckpoint();
        const auto saved = CProfileManager::Get()->ReadCheckpoint(point, CSettings::Get()->missionIndex1000, 0);
        std::fprintf(stderr, "cycle resume %zu bytes: %d\n", saved.size(),
                     int(script::DevRestoreCheckpoint(point, saved)));
    }
    const char* start = fsw::DevSwitch("FSW_DEV_BEHAVIOR_TICK");
    // (levelsave: the behaviours only before the save, the loaded run continues them)
    if (const char* names = fsw::DevSwitch("FSW_DEV_BEHAVIORS"); names && start && tick == std::atoi(start) && !index) {
        std::string list = names;
        for (size_t at = 0; at <= list.size();) {
            const auto end = std::min(list.find(',', at), list.size());
            const auto name = list.substr(at, end - at);
            const bool ok = script::CScriptManager::Get()->DevStartBehavior(CalcStrCRC(name.c_str()));
            std::fprintf(stderr, "cycle behavior %s %s %u\n", name.c_str(), ok ? "started" : "missing",
                         unsigned(MMI::BOLTVBlankCount));
            at = end + 1;
        }
    }
    const char* dir = fsw::DevSwitch("FSW_DEV_CYCLE_SHOTS");
    for (const int at : listed("FSW_DEV_CYCLE_SHOT_TICKS"))
        if (dir && at == tick) vk::screenshot(std::filesystem::path(dir) / ("t" + std::to_string(tick) + ".png"));
}
#endif

// Online crossplay check: every 100 ticks, and at each of the last 100 before the retreat, both instances log the game
// hash and a digest of every soldier's position bits (name CRC + x, y, z), so a Linux log and a Vita log of one session
// can be compared line by line. The lines end where the partner has left: from there the game goes its own way.
void syncProbe(int tick) {
    static int last = -1;
    const int end = onlineTick - previousAttemptTicks;
    if ((tick % 100 && (tick <= end - 100 || tick > end)) || tick == last) return;
    last = tick;
    if (!coop::Active()) return;
    uint32_t digest = 2166136261u;
    auto mix = [&](uint32_t v) {
        for (int shift = 0; shift < 32; shift += 8) digest = (digest ^ uint8_t(v >> shift)) * 16777619u;
    };
    unsigned count = 0;
    for (auto* actor : game::CAIManager::Get()->AllSoldiers()) {
        if (!actor->body) continue;
        ++count;
        mix(actor->name);
        for (float f : {actor->body->curPos.x, actor->body->curPos.y, actor->body->curPos.z}) {
            uint32_t bits;
            std::memcpy(&bits, &f, 4);
            mix(bits);
        }
    }
    std::fprintf(stderr, "cycle sync t%d hash %08x soldiers %u digest %08x\n", tick,
                 unsigned(CRandomManager::Get()->HashState()), count, unsigned(digest));
}

// Retry through the failure prompt, then use the pause menu's confirmation.
// During pause the simulation tick stands still, so advance one menu per frame.
void reload(int tick) {
    static int attempt, menuFrame;
    const int level = steps.front().level;
    // Take a clean checkpoint, then alternate knocked-out and dead soldiers
    // on subsequent attempts. The lesson controls its own invincibility.
    if (tick == sampleTick - 12 && attempt > 0 && attempt < passes * 2) {
        auto* team = game::CAIManager::Get()->GetTeamFromUI(1);
        if (team && team->leader) team->leader->QueueDamageState(attempt % 2 ? 4 : 6);
    }
    if (tick < sampleTick) return;
    if (menuFrame) {
        if (++menuFrame == 2) CallFunctionalButton(CalcStrCRC("SETUP_REDEPLOY_MENU"), nullptr);
        else if (menuFrame == 3) CallFunctionalButton(CalcStrCRC("CONFIRM_REDEPLOY"), nullptr);
        else {
            UIMB_Button1Pressed();
            menuFrame = 0;
            scriptedMenus = false;
            ++attempt;
        }
        return;
    }
    if (tick != sampleTick) return;
    const bool lesson = CSettings::Get()->levelCRC == CSettings::s_TrainingCRC;
    const auto bytes = MissionHandler::ReplayStart().size();
    int down = 0, dead = 0;
    for (auto* actor : game::CAIManager::Get()->AllSoldiers()) {
        if (!actor->human || actor->side != 0) continue;
        down += actor->human->bodyState == 4;
        dead += actor->human->bodyState == 6;
    }
    MMI::BootLog("reload %d %s restored %zu bytes, down %d dead %d", attempt, CSettings::Get()->pakPath,
                 bytes, down, dead);
    if (attempt && level >= 0 && (!bytes || CSettings::Get()->missionIndex1000 != level))
        return MissionHandler::Shutdown();
    if (attempt == passes * 2) {
        ++index;
        return ExitOnlineMission();
    }
    if (!attempt && !lesson && !script::SaveCheckpoint(ChapterCheckpoint())) return MissionHandler::Shutdown();
    if (attempt < passes) {
        ++attempt;
        auto* scripts = script::CScriptManager::Get();
        if (!lesson) return scripts->LoseMission(nullptr, 0, 0);
        for (const auto& item : scripts->Scripts())
            if (auto* training = dynamic_cast<script::LessonBase*>(item.get()); training && training->active) {
                training->OnLessonFailed();
                return;
            }
        return MissionHandler::Shutdown();
    }
    // Unlock this chapter on the test profile. Training's Redeploy opens
    // the campaign selector, whose default destination is Chapter 1.
    auto* profiles = CProfileManager::Get();
    if (level > 0 && level < 14)
        profiles->Profile(profiles->GetCurrentProfileIdx()).chaptersDone |= (1u << level) - 1;
    scriptedMenus = true;
    SetupPauseMenu(true);
    menuFrame = 1;
}

void play(int tick) {
#ifndef __vita__
    probe(tick);
#endif
    if (mode == "reload") return reload(tick);
    // (online: FSW_DEV_CYCLE_TICK, else tick 30)
    if (online) syncProbe(tick);
    // Peers can leave the previous mission on different ticks. Compare and schedule orders
    // on the new mission clock, counting earlier attempts only towards the run limit.
    if (tick + previousAttemptTicks != (online ? onlineTick : sampleTick) || index >= steps.size()) return;
    // The partner retreated first (its "partner left" box was acknowledged, the game went on solo): retreat as
    // planned, so the level is freed and the run ends complete.
    if (online && !coop::Active()) std::fprintf(stderr, "cycle partner left before step %u\n", unsigned(index + 1));
    const auto step = steps[index++];
    const char* names[] = {"retreat", "failure", "save", "continue", "win"};
    if (!sample(step.pass, names[step.action])) return MissionHandler::Shutdown();
#ifdef __vita__
    // Leave the submitted image on screen for a host capture.
    if (step.pass == 1) sceKernelDelayThread(1000000);
#else
    std::fprintf(stderr, "cycle %u %d %s %s %u\n", unsigned(index), step.pass,
                 CSettings::Get()->pakPath, names[step.action], unsigned(MMI::BOLTVBlankCount));
    if (const char* dir = fsw::DevSwitch("FSW_DEV_CYCLE_SHOTS"); dir && step.pass == 1) {
        if (!vk::screenshot(std::filesystem::path(dir) / (std::to_string(index) + ".png")))
            return MissionHandler::Shutdown();
    }
#endif
    if (step.action == Fail) return script::CScriptManager::Get()->LoseMission(nullptr, 0, 0);
    if (step.action == Win) return LoadNextCampaignMission(CalcStrCRC("none"));
    if ((step.action == Save && !script::SaveCheckpoint(ChapterCheckpoint())) ||
        (step.action == Continue && MissionHandler::ReplayStart().empty())) {
        std::fprintf(stderr, "cycle checkpoint failed\n");
        return MissionHandler::Shutdown();
    }
    ExitOnlineMission(); // shared ExitMissionImpl (Retreat)
}
}

#ifdef __vita__
bool MenuWarmup() { return panel && !index && g_IsInShell; }
void Observe() { peakHeap = std::max(peakHeap, unsigned(mallinfo().uordblks)); }
bool Start(std::string_view sequence) {
    // host:<level>:<tick> / guest:<level>:<tick>: one online chapter (the Deploy index) with the partner on the
    // fsw.ini [warriorspy] host, retreat at the tick (the desktop's FSW_DEV_CYCLE_MODE / _LEVEL / _TICK)
    // adhoc-host / adhoc-guest: the same over the system's ad hoc network (two handhelds or two Vita3K)
    // lan-host / lan-guest: the same over the LAN service (broadcast discovery on the Wi-Fi network)
    if (sequence.starts_with("host:") || sequence.starts_with("guest:") || sequence.starts_with("adhoc-host:") ||
        sequence.starts_with("adhoc-guest:") || sequence.starts_with("lan-host:") || sequence.starts_with("lan-guest:")) {
        const auto first = sequence.find(':'), second = sequence.find(':', first + 1);
        if (second == sequence.npos) return false;
        const int level = std::atoi(std::string(sequence.substr(first + 1, second - first - 1)).c_str());
        onlineTick = std::atoi(std::string(sequence.substr(second + 1)).c_str());
        if (onlineTick < 1) return false;
        steps = {{1, level, Retreat}};
        online = true;
        mode = std::string(sequence.substr(0, first));
        passes = 1;
        tracking = true;
        shell = menu;
        mission = play;
        return true;
    }
    if (sequence == "reload") {
        // Two retries and two Redeploys from Chapter 2's Oscar checkpoint.
        steps = {{1, 1, Retreat}};
    } else if (sequence == "benchmark") {
        // Lesson 1, Chapter 1 and Chapter 4. Hold the first menu for
        // the same number of frames as the missions.
        steps = {{1, -5, Retreat}, {1, 0, Retreat}, {1, 3, Retreat}};
        Benchmark();
    } else if (sequence != "all" && sequence != "repeat") return false;
    tracking = true;
    mode = sequence;
    if (mode != "repeat") sampleTick = 100;
    passes = mode == "repeat" ? 10 : mode == "reload" ? 2 : 1;
    shell = menu;
    mission = play;
    return true;
}
bool Complete() { tracking = false; return complete; }
#else
bool Start() {
    // the Vita's [vita] long_falls: a session with a Vita, or a replay recorded on one
    if (fsw::DevSwitch("FSW_DEV_LONG_FALLS")) fsw::game::CRagdoll::longFalls = true;
    const auto* path = fsw::DevSwitch("FSW_DEV_CYCLE_CSV");
    passes = std::atoi(fsw::DevSwitch("FSW_DEV_CYCLE"));
    mode = fsw::DevSwitch("FSW_DEV_CYCLE_MODE") ? fsw::DevSwitch("FSW_DEV_CYCLE_MODE") : "all";
    split = mode == "split";
    online = mode == "host" || mode == "guest" || mode == "adhoc-host" || mode == "adhoc-guest" ||
             mode == "lan-host" || mode == "lan-guest";
    // "level": one mission (FSW_DEV_CYCLE_LEVEL, the Deploy index), the behaviours FSW_DEV_BEHAVIORS (comma list)
    // started at FSW_DEV_BEHAVIOR_TICK, shots at FSW_DEV_CYCLE_SHOT_TICKS (comma list), retreat at the sample tick
    // "levelsave": the same, but a Kilo save at the sample tick, then the mission again from that save and a retreat
    // at the sample tick of the loaded run
    // "reload": FSW_DEV_CYCLE retries via Cross, then the same number via Pause / Redeploy
    const bool singleLevel = mode == "level" || mode == "levelsave" || mode == "reload";
    if (singleLevel) {
        const char* level = fsw::DevSwitch("FSW_DEV_CYCLE_LEVEL");
        if (!level) return false;
        if (mode != "levelsave") steps = {{1, std::atoi(level), Retreat}};
        else steps = {{1, std::atoi(level), Save}, {1, std::atoi(level), Continue}};
    } else if (const char* level = fsw::DevSwitch("FSW_DEV_CYCLE_LEVEL"); level && online) {
        steps = {{1, std::atoi(level), Retreat}};  // host / guest: one chapter
    }
    if (!path || passes < 1 ||
        (mode != "all" && mode != "short" && mode != "repeat" && mode != "menus" && !singleLevel && !split && !online))
        return false;
    if (const char* tick = fsw::DevSwitch("FSW_DEV_CYCLE_TICK")) {
        sampleTick = onlineTick = std::atoi(tick);
        if (sampleTick < 1) return false;
    }
    out.open(path);
#ifndef FSW_CYCLER_COUNTS
    out << "pass,level,action\n";
#else
    out << "pass,level,action,rss_kib,pss_kib,heap_bytes,arena_bytes,vk_bytes,allocations,buffers,images,pools,"
           "pipelines,fds,threads,voices,streams,decoders,bodies,actors,entities,"
           "cpu_texture,cpu_mesh,adpcm,pak_main,pak_texture,vk_texture,vk_target,vk_mesh,vk_upload,vk_other,"
           "arena_free,malloc_mapped,program_kib,library_kib,driver_kib\n";
#endif
    shell = menu;
    mission = play;
    return out.good();
}
bool Complete() {
#ifdef FSW_CYCLER_COUNTS
    if (!allocations.empty() || buffers || images || pools || pipelines || decoders) return false;
#endif
    return complete && out.good();
}
#endif
}
