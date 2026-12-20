#pragma once

#include <memory>
#include "game/level_data.h"

class CSoundController;
struct CSoundSource;

class CPositionedAmbientSound {
public:
    explicit CPositionedAmbientSound(const fsw::game::LevelAmbientSound& record)
        : sound(record), delay(record.timed ? record.interval : 0) {}
    bool Update(float dt, float time);
    void Stop();
    float CalcVolume(float distance) const;

private:
    fsw::game::LevelAmbientSound sound;
    float delay;
    std::shared_ptr<CSoundController> controller;
    std::shared_ptr<CSoundSource> source;
};
