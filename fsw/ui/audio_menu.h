#pragma once
#include <atomic>
#include <string>

namespace fsw::ini { struct Document; }
class CUIMenu;
namespace ui {
// A negative field leaves that item under the active profile's control.
struct AudioSettings {
    int sound = -1, music = -1, speech = -1, subtitles = -1, soundType = -1;
    int quality = 3;
    bool mute = false;
    // QoL (PC's VoiceEnabled): co-op voice 0 off, 1 open mic, 2 push to talk
    // while voiceKey (an SDL key name) is held. Off until the player turns it on.
    int voice = 0;
    std::string voiceKey = "V";

    void load(const fsw::ini::Document& doc);
    void save(fsw::ini::Document& doc) const;

    // Only the device callback reads this packed copy off the UI thread.
    std::atomic<int> output{3};
    void publish(int type) { output.store(quality | (mute ? 4 : 0) | (type == 0 ? 8 : 0)); }
};
inline AudioSettings& AudioOptions() {
    static AudioSettings settings;
    return settings;
}
void LayoutAudioMenu(CUIMenu& menu);
}  // namespace ui
