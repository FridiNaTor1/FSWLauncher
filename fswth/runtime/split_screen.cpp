#include "fswth/runtime/split_screen.h"

#include <algorithm>
#include <cfloat>

#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysPort.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CScriptManager.h"
#include "render/gpu.h"

namespace fswth::split_screen {

static Options g_Options;
static std::vector<int> g_Ports;
static int g_Window = -1;  // whose is drawn to; -1: the whole display

bool CanBeRow(int width, int height) {
    return width * 9 >= height * 32;
}

std::vector<Window> Divide(int count, int width, int height, const Options &options) {
    const int midX = width / 2, midY = height / 2;
    if (count <= 1)
        return {{0, 0, width, height}};
    if (count == 2) {
        // As in the first game: beside each other from 21:9 on
        const bool beside = options.pair == Pair::AUTOMATIC ? width * 9 >= height * 21 : options.pair == Pair::SIDE_BY_SIDE;
        if (beside)
            return {{0, 0, midX, height}, {midX, 0, width - midX, height}};
        return {{0, 0, width, midY}, {0, midY, width, height - midY}};
    }
    std::vector<Window> windows;
    if (options.row && CanBeRow(width, height)) {
        for (int i = 0; i < count; i++) {
            const int from = width * i / count, to = width * (i + 1) / count;
            windows.push_back({from, 0, to - from, height});
        }
        return windows;
    }
    const Window quarters[4] = {{0, 0, midX, midY}, {midX, 0, width - midX, midY}, {0, midY, midX, height - midY},
            {midX, midY, width - midX, height - midY}};
    if (count == 3 && options.wide)
        return {{0, 0, width, midY}, quarters[2], quarters[3]};
    return {quarters, quarters + 4};
}

void SetOptions(const Options &options) {
    g_Options = options;
}

const Options &GetOptions() {
    return g_Options;
}

static std::vector<Window> GetWindows() {
    int width, height;
    display::TargetSize(width, height);
    return Divide(local_players::Count(), width, height, g_Options);
}

bool IsWhole() {
    return CCinematicManager::Get().IsCineractiveMode() || CScriptManager::Get()._bGameOver;
}

static void Enter(int window) {
    if (window == g_Window)
        return;
    XBVideo *video = XBVideo::GetVideo();
    if (!video)
        return;
    g_Window = window;
    if (window < 0) {
        video->UseWholeScreen();
    } else {
        const Window w = GetWindows()[static_cast<size_t>(window)];
        video->UseWindow(window, w.width, w.height);
    }
    // The matrices are the video's, the last camera that was moved wrote them
    if (ZeroCamera *camera = video->_pCamera) {
        camera->SetFrustum();
        camera->SetViewMatrix(camera->_WorldMtx.GetInverse());
    }
}

Turn::Turn(int player) : _scope(player), _window(g_Window) {
    if (IsActive())
        Enter(player == 0 && IsWhole() ? -1 : player);
}

Turn::~Turn() {
    if (IsActive()) {
        local_players::Scope before(std::max(_window, 0));
        Enter(_window);
    }
}

int GetNearest(const ZeroVector3 &position) {
    int nearest = local_players::Current();
    float least = FLT_MAX;
    if (IsActive())
        local_players::ForEach([&] {
            const float distance = (ZeroVector3(XBVideo::GetVideo()->_pCamera->_WorldMtx.posit___) - position).GetLengthSq();
            if (distance < least) {
                least = distance;
                nearest = local_players::Current();
            }
        });
    return nearest;
}

void Cut() {
    if (IsActive())
        XBVideo::GetVideo()->CutWindow(local_players::Current());
    else
        fsw::gpu::Get().Cut();
}

void Compose() {
    if (!IsActive() || IsWhole())
        return;
    XBVideo &video = *XBVideo::GetVideo();
    const std::vector<Window> windows = GetWindows();
    if (windows.size() > static_cast<size_t>(local_players::Count()))
        video.BlitFill(ZeroColor(0u));
    for (int i = 0; i < local_players::Count(); i++) {
        const Window &w = windows[static_cast<size_t>(i)];
        video.ShowWindow(i, w.x, w.y, w.width, w.height);
    }
}

Window GetWindow(int player) {
    return GetWindows()[static_cast<size_t>(player)];
}

Window GetFree() {
    const std::vector<Window> windows = GetWindows();
    const auto count = static_cast<size_t>(local_players::Count());
    return windows.size() > count ? windows[count] : Window();
}

void DrawFree(void (*draw)()) {
    const Window w = GetFree();
    if (!w.width || !IsActive() || IsWhole())
        return;
    XBVideo &video = *XBVideo::GetVideo();
    const int window = local_players::Count();
    video.UseWindow(window, w.width, w.height);
    video.BeginScene();
    draw();
    video.EndScene();
    video.UseWholeScreen();
    video.ShowWindow(window, w.x, w.y, w.width, w.height);
}

void SetPlayers(const std::vector<int> &ports) {
    g_Ports = ports;
}

void Begin() {
    local_players::SetCount(static_cast<int>(g_Ports.size()));
    if (!IsActive())
        return;
    local_players::ForEach([] {
        if (local_players::Current() && !g_InputSysManager->_PhysicalDevices.GetSize())
            g_InputSysManager->InitDevices();
        g_InputSysPort->SetPrimaryPort(static_cast<unsigned int>(g_Ports[static_cast<size_t>(local_players::Current())]));
    });
}

void Leave() {
    Enter(-1);
    if (XBVideo *video = XBVideo::GetVideo())
        video->FreeWindows();
    local_players::SetCount(1);
}

}  // namespace fswth::split_screen
