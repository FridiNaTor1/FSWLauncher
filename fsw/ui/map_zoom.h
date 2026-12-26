#pragma once

#include <array>
#include <chrono>
#include <future>
#include <random>
#include <span>

#include "sound/xact.h"
#include "ui/map_pictures.h"
#include "render/display_list.h"

namespace fsw {
class PakView;

struct MapZoomData {
    struct Target { float x, y; };
    std::array<Target, 5> targets{};
    std::array<render::TextureImage, 6> images;
};

bool DecodeMapZoom(std::span<const uint8_t> block, MapZoomData& out);

class MapZoom {
public:
    enum class Quick { No, Mission, Shell };
    explicit MapZoom(bool shorter = false, Quick bypass = Quick::No) : shortened(shorter), quick(bypass) {}
    static Quick QuickLoad(int reason, bool fromShell, bool toShell, bool cooperative);
    ~MapZoom();
    MapZoom(const MapZoom&) = delete;
    MapZoom& operator=(const MapZoom&) = delete;

    bool Init(const PakView& pak);
    void StartBankAudio();
    bool ProgressUpdate(bool hideLoading = false);
    bool Poll();
    bool Finish(bool waitForPeer = false);
    // IsInited (0x171db8) stays set until Exit (0x1700b0). Only the
    // peer hold and final noise fade overlap mission input after Finish.
    bool BlocksPause() const { return stage == 20 || stage == 21; }
    bool HoldingMap() const { return stage == 20 && !doneLoading; }
    void SetDoneLoading() { doneLoading = true; }
    void DrawFade() const;
    void Advance(float seconds);
    // Port: a message box or a movie takes the screen. In co-op the last map and its loops are held until the partner has
    // loaded, and Chapter 1 asks about the unlocked bonus in between: the hold goes on in silence. Nothing without a map.
    static void Silence();
    bool DoneZooming() const { return stage >= 20 || quick != Quick::No; }
    bool WaitingForFeedback() const { return feedbackSeconds < 3; }
    int Stage() const { return stage; }
    float Fraction() const { return fraction; }

private:
    void Display(bool hideLoading) const;
    void DrawNoise(float opacity, float wide) const;
    void StopSound();
    static MapZoom* shown;  // between Init and the destructor
    void RemoveNoiseTextures();
    void ReleaseMap();
    // Port: the wide pictures (ui/map_pictures.h). `extent` 0: the install's own picture, only the 4:3 frame wide.
    void Adopt(int i);
    void Picture(int i, float x, float y, float r, float opacity, float hole = 0) const;
    void Below(int i, float x, float y, float r, float opacity, float hole) const;
    bool Wide() const;
    bool Showing() const { return stage < 21 && textures.back(); }
    std::array<std::future<maps::Picture>, 4> jobs;
    std::array<float, 6> extent{};
    std::array<uint32_t, 6> tone{};  // the pictures' mean colours
    bool doneLoading = false;
    std::array<MapZoomData::Target, 5> targets{};
    std::array<render::TextureId, 6> textures{};
    int stage = 0;
    float fraction = 0, elapsed = 0, indicatorSeconds = 0;
    bool shortened = false;
    Quick quick;
    float feedbackSeconds = 0;
    render::TextureId noise = 0, lines = 0;
    std::minstd_rand rng;
    float peak = 0, delay = 0, duration = 0, shift = 0, scroll = 0, frequency = 0;
    float jitter = 0;
    std::chrono::steady_clock::time_point nextUpdate{};
    int sound[3] = {-1, -1, -1};
    bool samples = false;
    std::unique_ptr<xact::Playback> sequence, interference, motor;
    float staticIntensity = 0;
    void UpdateBankAudio(float seconds);
    std::array<float,2> NoiseLevels(float fade) const;
    void Play(unsigned index);
};
}  // namespace fsw
