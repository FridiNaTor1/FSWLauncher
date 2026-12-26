#pragma once

#include <cstdint>
#include <vector>

#include "scene/scene_math.h"

namespace fsw::game {

class CAISoldier;
class CAITeam;
class CVehicle;

bool HaveSafeShotAt(const CAISoldier& actor, scene::Vec3 point, const scene::Vec3* position = nullptr);

struct CAIThreat {
    // 0x23dc60 (last known: +0x18): no level geometry between that position and `from`
    bool VisibleFromPos(const scene::Vec3& from) const;
    // the fire rules' "visible" (+0x40 == 0 and +0x60 bit 0 clear)
    bool Visible() const { return !lost && timeLeft == 0; }
    const CAISoldier* target = nullptr;
    scene::Vec3 current;
    scene::Vec3 lastKnown;
    float rating = 0;
    float timeLeft = 0;
    bool directLOS = false;
    bool lost = false;          // +0x60 bit 0
    bool unselectable = false;  // +0x60 bit 1: a lost contact rated 1e20 that the Choose* functions pass over
    bool shared = false;        // +0x60 bit 5
    bool peeking = false;       // +0x60 bit 4: found by a glance (GlanceFromPos 0x2408d0)
    bool hitReported = false;   // +0x60 bit 6: a damaging round was fired at it (FireBulletFX 0x138338)
    // Only vehicle observers mix vehicle and soldier contacts in the sorted list.
    const CVehicle* vehicle = nullptr;
};

class CAIThreatPool {
public:
    struct Contact {
        CAIThreat threat;
        unsigned references;
    };

    void Resync(const CAITeam& team);
    void AssignThreats(const CAITeam& team, bool force);
    void Update(CAITeam& team);
    const CAIThreat* GetAssignedThreat(const CAISoldier& observer) const;
    void Add(const CAIThreat& threat);
    void Refresh(const CAIThreat& threat);
    void Remove(const CAISoldier* target);
    const std::vector<Contact>& Contacts() const { return m_contacts; }

private:
    struct Assignment {
        const CAISoldier* observer;
        float score;
        const CAISoldier* target = nullptr;
    };
    std::vector<Assignment> m_assignments;
    bool m_dirty = true;
    std::vector<Contact> m_contacts;
};

class CAIThreatTracker {
public:
    void Update(CAISoldier& observer, float dt);
    void GlanceFromPos(CAISoldier& observer, const std::vector<CAISoldier*>& candidates,
                       const scene::Vec3& eye, const scene::Vec3& direction);
    void Update(const CVehicle& observer, const scene::Vec3& eye, bool discover);
    void Search(CAISoldier& observer, const std::vector<CAISoldier*>& candidates);
    void Incoming(CAISoldier& observer, const CAISoldier& source, int type, float scale = 1,
                  scene::Vec3 point = {});
    static void RemoveFromAllAttackerLists(const CAISoldier& source);
    bool HasActiveAttacker() const;  // GetDuckScore 0x19c9e0 > 0
    // CAIBullet (0x1c bytes, CAISoldier's attackers list +0x2b8 count / +0x2bc tail / +0x2c0 head): +0 the point,
    // +0xc the actor, +0x10 its age, +0x14 the TBulletType, +0x18 the scale. CRulesManager +0x30 (the constructor's
    // 1, nothing changes it) makes the age limit 1e20 and stops the ageing, so only RemoveFromBulletList 0x249328
    // (the age FLT_MAX) ends an entry before its actor stops seeing the soldier: `dropped`
    struct Attacker {
        const CAISoldier* source;
        int type;
        scene::Vec3 point;
        const CVehicle* vehicle = nullptr;
        int Side() const;
        bool dropped = false;
    };
    // the attackers block of CAISoldier::Idle 0x248470: an entry dropped, or whose actor's tracker no longer holds
    // the soldier as a visible contact (FindThreatByActor; +0x40 == 0 and +0x60 bit 0 clear), leaves the list
    void PruneAttackers(const CAISoldier& observer);
    void Incoming(CAISoldier& observer, Attacker event, float scale);
    const std::vector<Attacker>& Attackers() const { return m_attackers; }
    struct Pressure {
        float score = 0;
        bool hasAttacker = false;
        bool suppressed = false;
    };
    Pressure GetPressure() const;
    int FireStatus() const;  // 0 clear, 1 under fire, 2 heavy, 3 suppressed
    // SetThreatLock 0x2408a8. An enabled lock with no actor excludes all contacts.
    void SetThreatLock(bool enabled, CAISoldier* target) {
        m_lockEnabled = enabled;
        m_locked = enabled ? target : nullptr;
    }
    void SetVehicleOrder(uint32_t actorName) { m_orderTarget = actorName; }
    void RemoveContact(CAISoldier& observer, const CAISoldier& target);
    void Clear(CAIThreatPool* pool);
    const CAIThreat* ChooseThreat() const;
    const CAIThreat* ChooseThreatNoPeeking() const;
    const CAIThreat* ChooseCuriosity() const;
    const CAIThreat* ChooseThreatInArc(float cosine, const scene::Vec3& dir, const scene::Vec3& origin) const;
    // 0x2412a8 with no origin: the contacts in the observer's PointIsForward(cosine) or within short range
    const CAIThreat* ChooseThreatInArc(float cosine, const CAISoldier& observer) const;
    // 0x240f78 / 0x241150: short range takes precedence over the team assignment (CAIThreatPool::AssignThreats)
    const CAIThreat* ChooseLDRThreat(const CAISoldier& observer) const;
    const CAIThreat* ChooseThreatFromPool(const CAISoldier& observer) const;
    const CAIThreat* ChooseThreatInArcFromPool(float cosine, const CAISoldier& observer, bool fallback,
                                             const scene::Vec3* direction = nullptr,
                                             const scene::Vec3* origin = nullptr) const;
    // Vehicles are visible to the HUD but do not enter soldier assignments.
    const std::vector<const CVehicle*>& VisibleVehicles() const { return m_vehicles; }
    bool Knows(const CAISoldier& target) const;
    const std::vector<CAIThreat>& Contacts() const { return m_contacts; }
    // FindThreatByActor 0x241538: the contact whose actor (+0x4c) is the soldier or the vehicle
    CAIThreat* FindThreatByActor(const CAISoldier* soldier, const CVehicle* vehicle);

private:
    const CAIThreat* AssignedContact(const CAISoldier& observer) const;
    void SearchFrom(CAISoldier& observer, const std::vector<CAISoldier*>& candidates,
                    const scene::Vec3* eye, const scene::Vec3* direction);
    void Add(CAIThreat threat, CAIThreatPool* pool);

    std::vector<CAIThreat> m_contacts;
    std::vector<const CVehicle*> m_vehicles;
    // Non-hostile contacts never participate in team assignments or sightings.
    std::vector<CAIThreat> m_curiosities;
    std::vector<Attacker> m_attackers;
    // Each actor has one tracker. Compare its identity for the
    // facing exemption without retaining a typed target for attacks.
    const CAIThreatTracker* m_recent = nullptr;
    float m_recentTime = 0;
    bool m_lockEnabled = false;
    CAISoldier* m_locked = nullptr;
    bool Accepts(const CAISoldier* target) const { return !m_lockEnabled || m_locked == target; }
    uint32_t m_orderTarget = 0;  // vehicle observer, zero for unlocked orders
};

}  // namespace fsw::game
