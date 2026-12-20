#pragma once

#include <array>
#include <chrono>
#include <random>
#include <span>

#include "sound/xact.h"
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
    bool DoneZooming() const { return stage >= 20 || quick != Quick::No; }
    bool WaitingForFeedback() const { return feedbackSeconds < 3; }
    int Stage() const { return stage; }
    float Fraction() const { return fraction; }

private:
    void Display(bool hideLoading) const;
    void DrawNoise(float opacity) const;
    void StopSound();
    void RemoveNoiseTextures();
    void ReleaseMap();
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
