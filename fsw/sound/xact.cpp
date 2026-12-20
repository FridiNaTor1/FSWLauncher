#include "sound/xact.h"
#include "import/pc/audio.h"
#include "zero/random.h"
#include <algorithm>
#include <cmath>

namespace fsw::xact {
namespace {
// Local event envelopes and pitch must never advance a simulation stream.
unsigned roll() {
    static ZeroRandom mixer;
    return mixer.GetRand(10000);
}
float gain(int level) { return std::pow(10.0f, float(level) / 2000); }
}

// 0x102f9f00. Both bounds are inclusive. Unhandled modes use entry zero.
int Choices::pick(unsigned random, int parameter) {
    if (entries.empty()) return -1;
    unsigned i = 0;
    if (pinned && previous < entries.size()) {
        pinned = false;
        i = previous;
    } else if (mode == 0 || mode == 4 || (mode == 3 && parameter >= 0)) {
        const unsigned value = mode == 3 ? unsigned(parameter) : random;
        while (i < entries.size() && (value < entries[i].low || value > entries[i].high)) ++i;
        if (i == entries.size()) return -1;
        if (mode == 0 && i == previous) i = (i+1) % entries.size();
    }
    previous = i;
    return int(entries[i].index);
}

int Envelope::value() const {
    if (!active) return base;
    const int offset = elapsed >= duration ? curve.high :
        curve.low + int(int64_t(curve.high-curve.low) * elapsed / duration);
    return offset + (relative ? base : 0);
}

void Track::stop() {
    for (auto& voice : voices) MMI::StopSample(voice.handle);
    voices.clear();
}

// 0x102f3ff0 dispatches due events in bank order. 0x102f3d80 applies the
// track's current controls to all live waves, including earlier play events.
bool Track::update(unsigned ms, std::array<float,2> gains) {
    voices.remove_if([](const Voice& v) { return !MMI::CheckSample(v.handle); });
    while (next < events.size() && events[next].time <= clock) {
        const auto& event = events[next++];
        switch (event.kind) {
        case Event::Play:
        case Event::PlayVariation: {
            if (!event.waves || event.waves->entries.empty()) break;
            const int member = int(event.waves->entries.front().index);
            if (member <= 0) break;
            const unsigned passes = event.repeats == 65535 ? ~0u : event.repeats;
#ifdef __vita__
            // a long wave streams from the wave bank (the handheld's heap cannot hold a decoded music track)
            if (pc::levelAudio().streamed(uint32_t(member))) {
                if (event.kind == Event::PlayVariation) {
                    volume.base = std::clamp(volume.base + event.volume.draw(roll()),-6400,0);
                    pitch.base = std::clamp(pitch.base + event.pitch.draw(roll()),-8192,8192);
                }
                struct Wave { uint32_t member; unsigned passes; };
                auto& voice = voices.emplace_back();
                auto& sample = voice.sample;
                sample.info.rate = uint16_t(pc::levelAudio().waveRate(uint32_t(member)));
                sample.info.flags = uint16_t(MMI::kAudioStream |
                                    (pc::levelAudio().waveChannels(uint32_t(member)) == 2 ? MMI::kAudioStereo : 0));
                sample.streamData = std::make_shared<Wave>(Wave{uint32_t(member), passes});
                sample.openStream = [](const MMI::AudioSample& s) {
                    const auto& w = *static_cast<const Wave*>(s.streamData.get());
                    return pc::levelAudio().stream(w.member, w.passes);
                };
                voice.handle = MMI::PlaySampleWithFlagsVolumeRatePriChain(&sample,0,0,0,0,1,nullptr);
                if (voice.handle < 0) voices.pop_back();
                break;
            }
#endif
            auto data = pc::levelAudio().wave(member,passes);
            if (!data) break;
            if (event.kind == Event::PlayVariation) {
                volume.base = std::clamp(volume.base + event.volume.draw(roll()),-6400,0);
                pitch.base = std::clamp(pitch.base + event.pitch.draw(roll()),-8192,8192);
            }
            auto& voice = voices.emplace_back();
            auto& sample = voice.sample;
            sample.sound = data;
            sample.info.rate = uint16_t(data->rate);
            if (data->channels.size() == 2) sample.info.flags = MMI::kAudioStereo;
            // Xbox stores the repeated part separately. A one-shot key-on
            // would enter silence instead of playing that part.
            const int flags = passes == ~0u && data->channels.front().endRepeats ? 8 : 0;
            voice.handle = MMI::PlaySampleWithFlagsVolumeRatePriChain(&sample,flags,0,0,0,1,nullptr);
            if (voice.handle < 0) voices.pop_back();
            break;
        }
        case Event::Stop: stop(); break;
        case Event::Marker: break;
        case Event::Loop:
            restart = next;
            loopTime = clock;
            repeats = event.repeats;
            break;
        case Event::Sends: sends = event.sends; break;
        case Event::Pitch:
        case Event::Volume: {
            const bool tune = event.kind == Event::Pitch;
            auto& control = tune ? pitch : volume;
            auto range = tune ? event.pitch : event.volume;
            if (event.ramp) {
                control = {control.base,range,event.duration,0,event.relative,true};
            } else {
                const int base = event.relative ? control.base : 0;
                control.base = std::clamp(base + range.draw(roll()),tune ? -8192 : -6400,tune ? 8192 : 0);
            }
            break;
        }
        }
        if (next == events.size() && repeats && clock != loopTime) {
            next = restart;
            clock = loopTime;
            if (repeats != 65535) --repeats;
        }
    }
    if (!voices.empty()) {
        const float level = gain(std::clamp(volume.value(),-6400,0)) * (boost ? 2 : 1);
        for (unsigned i = 0; i < 2; ++i) gains[i] = std::min(1.f,gains[i]*level*gain(sends[i]));
        const float factor = std::exp2(float(std::clamp(pitch.value(),-8192,8192))/4096);
        for (auto& voice : voices) {
            MMI::SetSampleAtten(voice.handle,gains[0],gains[1]);
            MMI::SetSampleRate(voice.handle,unsigned(std::lround(voice.sample.info.rate*factor)));
        }
    }
    clock += ms;
    volume.elapsed += ms;
    pitch.elapsed += ms;
    return next < events.size() || !voices.empty();
}

void Playback::start(const Sound& sound, std::span<const Selection> selected) {
    for (auto& track : tracks) track.stop();
    tracks.clear();
    tracks.reserve(sound.tracks.size());
    unsigned ordinal = 0;
    for (const auto& events : sound.tracks) {
        // The importer numbers tracks with playable waves. Keep control
        // events in bank order, and never mutate a shared wave list.
        const bool audible = std::any_of(events.begin(), events.end(), [](const Event& event) {
            return event.waves && std::any_of(event.waves->entries.begin(), event.waves->entries.end(),
                                             [](auto entry) { return entry.index != 0; });
        });
        if (!audible) continue;
        const unsigned number = ordinal++;
        const auto choice = std::find_if(selected.begin(), selected.end(),
                                         [number](Selection item) { return item.track == number; });
        if (choice == selected.end()) continue;
        auto& track = tracks.emplace_back();
        track.events = events;
        for (auto& event : track.events) {
            if (!event.waves || event.waves->entries.size() <= 1) continue;
            const auto& entries = event.waves->entries;
            auto waves = std::make_shared<Choices>();
            if (choice->wave < entries.size()) waves->entries.push_back(entries[choice->wave]);
            event.waves = std::move(waves);
        }
        track.volume.base = sound.volume;
        track.pitch.base = sound.pitch;
        track.boost = sound.boost;
    }
}
void Playback::startLocal(const Sound& sound) {
    for (auto& track : tracks) track.stop();
    tracks.clear();
    tracks.reserve(sound.tracks.size());
    for (const auto& events : sound.tracks) {
        auto& track = tracks.emplace_back();
        track.events = events;
        track.volume.base = sound.volume;
        track.pitch.base = sound.pitch;
        track.boost = sound.boost;
        for (auto& event : track.events) {
            if (!event.waves || event.waves->entries.size() <= 1) continue;
            auto choices = *event.waves;
            const int wave = choices.pick(roll());
            event.waves = std::make_shared<Choices>();
            if (wave > 0) event.waves->entries.push_back({unsigned(wave),0,9999});
        }
    }
}

void Playback::pause(bool paused) {
    for (auto& track : tracks) for (auto& voice : track.voices) {
        if (paused) MMI::PauseSample(voice.handle);
        else MMI::ResumeSample(voice.handle);
    }
}
Playback::~Playback() {
    for (auto& track : tracks) track.stop();
}
}  // namespace fsw::xact
