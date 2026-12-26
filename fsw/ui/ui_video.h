#pragma once
// CVideoObject / CVideoManager (fsw/video/video_table.h has the tables and the original's behaviour): what a
// CUIVideoControl plays.
//   PSS (type 0): MMI::PlayMovie, full screen and blocking, inside Load (the THQ / Pandemic / MMI logos, the attract
//     loop); a button press (mmivCheckForButton) stops it.
//   IPU (type 1): an IPUSTREAM on BOLT/MMIVIDEF.BLT group 0, advanced by Play(0.02) per Update, drawn as a quad;
//     panels (member < 0) show a sixth of the IPU picture playing (FSW1: the main menu's six panels).
#include <cstdint>
#include <memory>

#include "ui/ui_core.h"

namespace fsw::media { class Bink; }
namespace MMI {
class IPUSTREAM;
struct AudioSample;
}

bool HasUsVideoArchive();

class CVideoPlayer {
public:
    CVideoPlayer();
    ~CVideoPlayer();
    void Load(uint32_t video, bool once);
    void Update(uint32_t ms);
    void Submit(ui::Vec2 pos, float w, float h);
    bool Done() const;  // no decoder, or a non-looping movie that ended (CVideoObject +0x1d)

private:
    void StopAudio();
    void ReleaseMovie();
    std::unique_ptr<fsw::media::Bink> m_movie;
    uint32_t m_texture = 0;
    unsigned m_ticks = 0;
    bool m_once = false;
    std::unique_ptr<MMI::AudioSample> m_audio;
    int m_handle = -1;
    int m_index = -1;
    bool m_panel = false;
    float m_v0 = 0;
    bool m_ended = true;
    uint32_t m_video = 0;  // CVideoObject +0xdc: the last video loaded (its decoder is removed with the player)
    std::shared_ptr<MMI::IPUSTREAM> m_stream;
    // dev: how a stream's pictures came (boot.log line when it is released): new pictures, pictures passed over,
    // Updates between new pictures (1, 2, 3, 4 or more) and the wall-clock gaps between them
    struct Shown {
        int last = -1;
        unsigned pictures = 0, dropped = 0, updates = 0, cadence[4] = {};
        unsigned slow = 0;  // gaps over 1.5 picture times
        double maxMs = 0, sumMs = 0;
        int64_t lastUs = -1;
    } m_shown;
    void LogShown();
};

// MMI::PlayMovie 0x3d5ce0 for a PSS file (game path "cdrom0:\VIDEO\THQ.PSS;1"): blocks, one picture per movie frame
// through Display::LoadImage, until the end or a button. False when the file does not open.
bool PlayMovie(const char* gamePath);
// QoL: the port's own start-up film, blocking like PlayMovie (runtime/start_film.h). It takes the place of the three before the
// title (fsw.ini [extras] start_film). Null: this program has none, the original's are shown.
extern void (*gStartFilm)();
// The video panels' shared IPU stream is released and CVideoManager::RemoveAll 0x1ec6c8 drops every decoder (when
// the menu's video controls are freed).
void FreeVideoStreams();
// CVideoManager +0 (0x1ec410 / 0x1ec5d0): the number of decoders alive, one per distinct video of the table that a
// CVideoObject loaded (Create returns the existing one for the same name; ~CVideoObject removes its last one;
// RemoveAll on a menu change). A full-screen movie's decoder stays after its blocking playback, so a menu with only
// its movie counts 1, which CUIMenu::Render 0x1e25c0 reads to leave out the menu bitmap (and its zoom).
int VideoDecoderCount();
// Whether a movie covered the whole picture in the frame drawn last (CVideoPlayer::Submit's full-screen quad, opaque,
// with the wide sides blacked out), cleared by the call and when a player releases its movie: the mission's paused 3D
// view behind it cannot be seen, so the Vita leaves it undrawn.
// Any button held on any controller (mmivCheckForButton).
bool AnyControllerButton();
bool TakeFullScreenVideo();
