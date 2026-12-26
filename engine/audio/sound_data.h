#pragma once
// The engine's platform-neutral sound data: what an importer (engine/import/ps2/sound for the PS2 disc's VAG data;
// PC / Xbox formats later) hands the mixer (engine/audio/mixer.h). Nothing here knows a disc format.
//
//   SoundData     a sound loaded whole at load time: PCM or compressed blocks per channel, its rate, and how it ends
//                 (what the voice does after the last sample: stop, or go on with the loop part).
//   StreamSource  a sound decoded while it plays (music, speech, long effects): the mixer pulls PCM frames from it
//                 ahead of playback (Mixer::Feed) and rewinds it when a looping stream reaches its end.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace fsw::audio {

// Immutable block data shared by voices. Only the importer knows how
// the codec represents samples. Decoding must not allocate or perform I/O.
struct SampleBlocks {
    struct State { int history[2]{}; };
    static constexpr size_t frames = 28;
    std::vector<uint8_t> encoded;
    size_t count = 0;
    void (*decode)(const uint8_t*, size_t, State&, int16_t*) = nullptr;
};

// One channel of a loaded sound.
struct SoundChannel {
    SampleBlocks blocks;
    size_t mainFrames() const { return blocks.decode ? blocks.count * SampleBlocks::frames : pcm.size(); }
    size_t loopFrames() const { return blocks.decode ? mainFrames() - loopStart : loop.size(); }
    std::vector<int16_t> pcm;   // from the start to the end (the first pass)
    // What follows the end:
    //   endRepeats false: the voice stops at the end, looping or not.
    //   endRepeats true:  a looping voice continues with `loop` (repeated for ever); a one-shot voice continues
    //                     with silence until the mixer's status poll keys it off.
    bool endRepeats = false;
    // The repeated part (decoded once more with the decoder state at the end of the first pass, so the pass after
    // the end sounds as the original's continuous decode does). Empty: the sound has no loop point (a looping voice
    // stops at the end).
    std::vector<int16_t> loop;
    unsigned repeats = 0;       // extra passes over pcm before the normal end, ~0u for endless
    size_t loopStart = 0;       // where the loop part starts in `pcm` (information: tools / tests)
};

struct SoundData {
    int rate = 0;                       // Hz
    std::vector<SoundChannel> channels; // 1 or 2
    size_t Bytes() const {
        size_t n = 0;
        for (const SoundChannel& c : channels) n += c.blocks.encoded.size() + (c.pcm.size() + c.loop.size()) * sizeof(int16_t);
        return n;
    }
};

// A loaded sound that is still on the disc or card: the mixer's reader thread (Mixer::StartReader) fetches it, and the
// voices keyed on it start then.
class SoundLoader {
public:
    virtual ~SoundLoader() = default;
    virtual std::shared_ptr<const SoundData> Load() = 0;  // null = it does not read (its voices become free)
};

// A sound decoded while it plays. Used only by the thread that decodes ahead (Mixer::Feed: the game thread, or the
// mixer's reader thread), never by the audio device thread. A source therefore keeps its own file and decoder.
class StreamSource {
public:
    virtual ~StreamSource() = default;
    virtual int Channels() const = 0;
    // Up to `frames` frames (interleaved when Channels() == 2); 0 = the end of the data (or a read error).
    virtual size_t Read(int16_t* out, size_t frames) = 0;
    // Back to the first frame for a looping stream. The decoder's history carries on (the original's stream
    // decodes the data continuously across the loop); false when the source cannot rewind.
    virtual bool Rewind() = 0;
};

}  // namespace fsw::audio
