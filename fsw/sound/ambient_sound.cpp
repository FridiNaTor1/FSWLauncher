#include "sound/ambient_sound.h"

#include <cmath>
#include <limits>
#include "managers/random_manager.h"
#include "sound/sound_engine.h"

// 0x15f560. The slope uses the entire outer radius, including the flat centre.
float CPositionedAmbientSound::CalcVolume(float distance) const {
    const float d = std::abs(distance);
    const float outer = sound.nearRadius + sound.nearRadius * 2.5f;
    if (d < sound.nearRadius) return 0.8f;
    if (d > outer || outer <= 0) return 0;
    return (1 - (d - sound.nearRadius) * (1 / outer)) * 0.8f;
}

void CPositionedAmbientSound::Stop() {
    if (controller) controller->Stop(true);
    controller.reset();
    source.reset();
}

// 0x15f5e8. The controller survives the end of a sample. The PAL controller's
// +0x2c stays clear even when its BOLT slot has been recycled (air3, bridge9).
bool CPositionedAmbientSound::Update(float dt, float time) {
    auto* engine = CSoundEngine::Get();
    const auto delta = engine->ListenerPosition() - sound.position;
    const float d2 = fsw::scene::Dot(delta, delta);
    const float limit = sound.limited ? sound.range * sound.range :
                        sound.radial ? std::numeric_limits<float>::max() : 10000.0f;
    auto updateVolume = [&] {
        const float gain = CalcVolume(std::sqrt(d2));
        if (sound.complex) controller->SetParameter("distance", 1 - gain);
        else if (source) {
            // CSoundSource::SetVolume 0x1653c0. BOLT consumes its dirty flag
            // but reapplies the cue's own +0x28c gain to the sample.
            source->volume = gain * 0.75f * 0.25f * gfMMIAVolumeEffects;
            source->volumeChanged = true;
        }
    };
    if (controller) {
        if (sound.complex) updateVolume();
        if (d2 > limit) {
            controller->Stop(false);
            controller.reset();
        } else if (sound.radial && d2 > sound.farRadius * sound.farRadius) Stop();
        else if (source) updateVolume();
        return true;
    }
    if (d2 > limit) return true;
    if (sound.timed) {
        delay -= dt;
        if (delay + dt > 0) return true;
        const float random = CRandomManager::Get()->GetSoundRand()->GetRandFloat() - 0.5f;
        delay += sound.interval + sound.variation * (random + random);
    }
    if (sound.radial && d2 > sound.farRadius * sound.farRadius) return true;
    if (time < 1.0f) return true; // GetStreamLoad 0x164ae8 always returns zero.
    if (!sound.radial) {
        controller = engine->PlayControlledAt(sound.cue, -1, sound.position);
    } else if (sound.complex) {
        controller = engine->PlayControlledMultichannel(sound.cue);
        if (controller) updateVolume();
    } else {
        if (!source) {
            // +0x74 holds a flat source across updates. PAL also copies the emitter transform.
            source = engine->Get2DSource();
            source->position = sound.position;
        }
        updateVolume();
        controller = engine->PlayControlledOn(source, sound.cue, -1, true);
    }
    return controller != nullptr;
}
