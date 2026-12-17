#pragma once

#include <string_view>
#include <cstdint>

namespace fsw::gxm { class Renderer; }

// Installed only by developer builds.
namespace fsw::cycle {
inline bool (*shell)() = nullptr;
inline void (*mission)(int tick) = nullptr;
// FSW_DEV_UI drives the mission's menus: no automatic Cross presses.
inline bool scriptedMenus = false;
// FSW_DEV_TEAMORDERS drives the squads: no automatic Cross while the mission HUD takes input (the HUD would send the
// current team's reorient order, which ends every scripted move a few frames later)
inline bool scriptedOrders = false;
// A failed mission repeats the order schedule. Ordinary checkpoint loads do not.
inline bool retryOrders = false;
inline int previousAttemptTicks = 0;
// called with -1 when a mission's load is done (before MissionHandler::Enter), then after every MissionHandler::Process with the mission's logic
// tick (the runtime: route Mission anchors, FSW_DEV_SHOTS)
inline void (*devTick)(int tick) = nullptr;
// called with each script callback's name as CScriptManager runs it (the runtime: route Wait anchors)
inline void (*devScript)(const char* name) = nullptr;
#ifdef __vita__
inline void (*panel)() = nullptr;
// The developer benchmark: present every tick, no VBlank wait.
inline bool uncapped = false;
#endif
void Deploy(int lesson, unsigned chapter, bool resume);
#ifdef FSW_LEVEL_CYCLER
#ifdef __vita__
void Observe();
void Benchmark();
void Presented(uint64_t before, unsigned streamBytes, unsigned ringBytes, const gxm::Renderer& renderer);
bool MenuWarmup();
bool Start(std::string_view sequence);
#else
bool Start();
#endif
bool Complete();
#endif
}
