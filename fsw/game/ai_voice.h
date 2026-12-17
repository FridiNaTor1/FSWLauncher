#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "scene/scene_math.h"

class CSoundController;
struct CSoundSource;

namespace fsw::game {

class CAISoldier;
class CAITeam;

// MVOMacroEvent carries the order's participants and, for point signals, its destination.
struct MVOMacroEvent {
    uint32_t type = 0;
    CAITeam* team = nullptr;
    CAISoldier* soldier = nullptr;
    CAISoldier* other = nullptr;
    scene::Vec3 destination;
};

class CAIVOManager;

class CAIVOSubscriber {
public:
    uint32_t wildcard = 0;
    CAISoldier* named = nullptr;
    uint32_t handSignal = 0;
    uint32_t flags = 0;
    std::string cue;
    bool cueUsesSoldierName = false;
    float priority = 0, probability = 0;
    std::vector<uint32_t> cinematics;
    float maxDistance = 0, delay = 0;
    uint32_t chain = 0;

    void Activate(CAIVOManager& manager, const MVOMacroEvent& event, float bucketPriority,
                  float bucketProbability, uint32_t bucketFlags, bool schedule);
    void Update(CAIVOManager& manager, float dt, float bucketPriority, float bucketProbability, uint32_t bucketFlags);
    static std::vector<CAISoldier*> BuildWildcardSoldierList(const MVOMacroEvent& event, uint32_t wildcard);

private:
    void QueueLine(const MVOMacroEvent& event, CAISoldier& speaker, float bucketPriority, uint32_t bucketFlags);
    MVOMacroEvent pending;
    float remaining = 0;
};

class CAIVOManager {
public:
    static CAIVOManager* Get();
    void Reset();
    bool Setup();
    bool Load(std::string_view csv);
    void SetEnabled(bool enabled) { m_enabled = enabled; }
    bool Enabled() const { return m_enabled; }
    void Dispatch(const MVOMacroEvent& event);
    void Send(const MVOMacroEvent& event);
    void SendSighting(CAISoldier& observer, const CAISoldier& target, const scene::Vec3& position);
    void ProcessMessages();
    std::shared_ptr<CSoundController> PlayRadioSound(uint32_t cue, uint32_t speaker);
    void Update(float dt);
    void MicroEvent(uint32_t type, CAITeam* team, CAISoldier* soldier);
    int MusicIntensity();
    size_t BucketCount() const { return buckets.size(); }
    size_t SubscriberCount(uint32_t type) const;
    const std::vector<MVOMacroEvent>& PendingMessages() const { return messages; }  // (tests)

private:
    friend class CAIVOSubscriber;

    struct Bucket {
        uint32_t type = 0;
        float threshold = 0, decay = 0, cooldown = 0;
        float priority = 0, probability = 0;
        uint32_t flags = 0;
        struct Micro {
            uint32_t type;
            float weight;
        };
        std::vector<Micro> microEvents;
        std::vector<CAIVOSubscriber> subscribers;
        float remaining = 0, size = 0;
        MVOMacroEvent lastEvent;
    };
    struct Relationship {
        CAISoldier* from;
        CAISoldier* to;
        float time;
    };
    struct RadioCall {
        uint32_t cue;
        uint32_t speaker;
        float param;
        float elapsed = 0.0f;
        std::shared_ptr<CSoundController> line;
        bool Update(float dt, const std::shared_ptr<CSoundSource>& source);
    };

    Bucket* FindBucket(uint32_t type);
    void Activate(Bucket& bucket);
    bool HasRelationship(const CAISoldier* from, const CAISoldier* to) const;
    std::vector<Bucket> buckets;
    std::vector<Relationship> relationships;
    std::vector<MVOMacroEvent> messages;
    std::shared_ptr<CSoundSource> radioSource;  // +0xc, shared by the preview and delayed radio lines
    std::vector<RadioCall> radioCalls;
    bool m_enabled = true;  // +0x40 bit 0: macro dispatch and bucket updates
};

}  // namespace fsw::game
