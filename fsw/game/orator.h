#pragma once
// A soldier's voice (C:/FSW/FSW/AI/AIOrator.cpp, SLES_531.14; CAISoldier +0x214):
//   CAIOrator::Setup 0x29fd20 (+0x9c the current oration's priority, 10 at rest; +0xa0 bit 0 its "exclusive" flag),
//   AddOration 0x29fd60 (a CAIOration into the priority-sorted queue +4, then Update(0)), Busy 0x29ff60,
//   BuildCueName 0x2a0030 ("Speech::" + lower("VO_<speaker>_<cue>"): the speaker "platoonleader" for the platoon
//   leader, "civilian" for civilians, "npcSoldier1" for the side-1 soldiers of a training level, else the soldier's
//   name), Update 0x2a01b0 (the playing line's time +0x10, the queue's head played: CheckCueExistance, PlaySound,
//   the controller's length), PlaySound 0x2a0760 (the platoon leader of a training level speaks through the 2D
//   source with the sky random generator; everybody else through his 3D source).
//   CAIVOSubscriber::ChooseStressedCue 0x244a40 falls back to "_normal" because the PS2 build's CSoundBank lookup
//   returns -1 for every candidate (0x165738); the PC build's (FSW.dll 0x10123980, FindCueIndex 0x102e3970) finds
//   the "_panic" / "_underfire" / "_tng" variants, the default here ([extras] stressed_voices).
// The CCinematic lines a soldier speaks go through his orator (CCinematic::Update 0x17b480: ChooseStressedCue +
// AddOration(1.0); the cinematic waits while the orator is Busy).
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "scene/scene_math.h"

class CSoundController;

namespace fsw::game {

class CAISoldier;

class CAIOrator {
public:
    struct Oration {  // CAIOration (0x60)
        std::string cue;   // the line ("Lesson1_PL_1_normal")
        float priority = 0;
        bool exclusive = false;
        bool radio = false;
        bool point = false;
        scene::Vec3 destination{};
    };
    explicit CAIOrator(CAISoldier* s) : soldier(s) {}
    void AddOration(const std::string& cue, float priority);
    void AddOration(Oration oration);
    void Flush(float threshold);
    bool HandsignalInQueue() const;
    bool Busy(float threshold) const;
    void Update(float dt);
    static std::string BuildCueName(const CAISoldier* s, const std::string& cue, bool speechPrefix);
    static std::string ChooseStressedCue(const std::string& cue, const CAISoldier* s);

    CAISoldier* soldier = nullptr;           // +0
    std::vector<Oration> queue;              // +4 (sorted by priority, the lowest first)
    std::shared_ptr<CSoundController> ctrl;  // +0xc
    float timeLeft = 0;                      // +0x10
    int subtitleDelay = 0, subtitleSound = -1;  // +0x14, +0x18
    float priority = 10.0f;                  // +0x9c
    bool exclusive = false;                  // +0xa0 bit 0
    std::string lastCue;                     // (the logs and the tests)
};

// The orators of the mission's soldiers (each CAISoldier's +0x214, updated with the soldier's AI update).
class CAIOratorManager {
public:
    static CAIOratorManager* Get();
    void Reset() { m_orators.clear(); }
    CAIOrator* Find(const CAISoldier* soldier) const;
    CAIOrator* For(CAISoldier* s);  // created on first use

private:
    std::vector<std::unique_ptr<CAIOrator>> m_orators;
};

}  // namespace fsw::game
