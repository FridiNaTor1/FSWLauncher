#pragma once
// The fire orders' line-of-sight actions (C:/FSW/FSW/AI/Actions; Ten Hammers names fsw/ai/actions/
// caiteamgetlosaction.cpp, caisoldiergetlosaction.cpp; SLES_531.14), ported:
//
//   CAITeamGetLOSAction (0x2b4, a CAISequenceAction; CAITeamFireAction::LateSetup makes it at step 1 for an open (not
//                        corner) fire): Setup 0x273858, LateSetup 0x274070 (the soldiers sorted by how far along the
//                        aim's ray (the team's centroid -> the first target point, 1000 times further) their feet's
//                        nearest point lies from the target point (CList::InsertSortedPtr: ascending, ties after);
//                        each engaging soldier a CAISoldierGetLOSAction at start step = his place in that order, so
//                        they check one after the other), MidSetup 0x274568 (once the last step is reached: the
//                        soldiers that do not engage move to FindRearPosition 0x273c20), Update 0x2748c0, Finish
//                        0x2747d8 (the team's +0x13c bit 2 cleared), the per-soldier predictions (+0x8c, 5 x 0x24:
//                        FindPrediction 0x274988, CanPredict, HavePrediction, Get / SetFuturePos, Height, Dir)
//   CAISoldierGetLOSAction (0x94, a CAICompoundAction): Setup 0x25e1e8, MidSetup 0x25f700 (the soldier's own place
//                        first: PosValid; else FindPos 0x25f140 (places round him towards the target) and a
//                        CAISoldierPathAction there; else BringUpRear 0x2601a0), Update 0x2605f0 (in place: after
//                        CAISoldier::CalcDesyncTime the posture PosValid chose (SetStopPosture), CAIScanner::Scan to
//                        the target, the predictions, Finish), PosValid 0x25e4f8 (the line from 1.5 m (standing) and
//                        1.1 m (kneeling: posture 3, else standing 1) above the ground plane y 0 to the target
//                        (CAISoldier::HaveLOS 0x24ad70: three rays, the middle and 0.5 m to each side), not within
//                        6 m of the first soldier's place, not at a wall closer than FORMATION_EDGESELECTIONSNAPDISTANCE
//                        - 0.1, in the soldier's own building / outside, no teammate closer than
//                        FORMATION_LINEFORMATIONSPACING - 0.1, and the teammates in the line of fire (within 4.5 m
//                        and ahead within CAISoldier::GetFratricideDot 0x246df8) decide kneeling / standing)
#include <cstdint>

#include "game/ai_actions.h"

namespace fsw::game {

class CAITeam;
class CAISoldier;

class CAITeamGetLOSAction : public CAISequenceAction {
public:
    struct Prediction {  // CAIGetLOSPrediction (0x24)
        CAISoldier* soldier = nullptr;  // +0
        scene::Vec3 pos;                // +4
        scene::Vec3 dir;                // +0x10
        int height = 0;                 // +0x1c (GetPostureHeight: 0 prone, 1 kneeling, 2 standing)
        bool have = false;              // +0x20
    };
    // 0x273858 (team, the five target points (+0x2c), the five point assignments (+0x68), start, b1 (bit 1: the
    // soldiers test their cover), pos (bit 2: the position the soldiers measure from), b3 (bit 3), b5, b6 (bit 5 /
    // 6: the team avoider), the move posture (+0x2a8), the cosine (+0x2ac), b7..b10 (bits 7..10)); the formation
    // argument (bit 4) supplies arrival slots for a bound
    bool Setup(CAITeam& t, const scene::Vec3* points, const int* assign, uint16_t start, bool b1,
               const scene::Vec3* pos, bool b3, bool b5, bool b6, int posture, float cosine, bool b7, bool b8,
               bool b9, bool b10, const CAIFormation* arrival = nullptr);
    void LateSetup() override;
    void MidSetup() override;
    bool Update(float dt) override;
    void Finish(bool cancelled) override;
    bool ClearToMove(CAISoldier* s) override { return !(bits & 0x40) || avoider.ClearToMove(s); }
    scene::Vec3 FindRearPosition(CAISoldier* s);  // 0x273c20

    Prediction* FindPrediction(const CAISoldier* s);
    bool CanPredict(const CAISoldier* s) { return FindPrediction(s) != nullptr; }
    bool HavePrediction(const CAISoldier* s) { return FindPrediction(s)->have; }
    scene::Vec3 GetFuturePos(const CAISoldier* s) { return FindPrediction(s)->pos; }
    int GetFutureHeight(const CAISoldier* s) { return FindPrediction(s)->height; }
    scene::Vec3 GetFutureDir(const CAISoldier* s) { return FindPrediction(s)->dir; }
    void SetFuturePos(const CAISoldier* s, const scene::Vec3& p);
    void SetFutureHeight(const CAISoldier* s, int h);
    void SetFutureDir(const CAISoldier* s, const scene::Vec3& d);

    CAITeam* team = nullptr;        // +0x28
    scene::Vec3 points[5];          // +0x2c
    int assign[5] = {};             // +0x68
    CAISoldier* bySlot[4] = {};     // +0x7c (the soldier given each target point)
    Prediction pred[5];             // +0x8c
    uint16_t count = 0;             // +0x140 (the soldiers given a CAISoldierGetLOSAction)
    CAISoldier* first = nullptr;    // +0x144 (the first of them)
    scene::Vec3 pos;                // +0x148 (bit 2)
    CAIFormation formation;         // +0x154
    CAITeamAvoider avoider;         // +0x1f0
    int posture = 0;                // +0x2a8 TMovePosture
    float cosine = 0;               // +0x2ac
    uint32_t bits = 0;              // +0x2b0 (0 updated once, 1..10 the Setup flags above)
};

class CAISoldierGetLOSAction : public CAICompoundAction {
public:
    // 0x25e1e8 as CAITeamGetLOSAction::LateSetup calls it (soldier, the target point, the team action, the first
    // soldier (null for the first), his place in the order (the float +0x4c; also the start step), b0 (bit 0), pos
    // (bit 2: +0x38 and +0x50), b1 (bit 1: the cover test), b3 (bit 3), the move posture, the cosine, bits 8..13)
    bool Setup(CAISoldier& s, const scene::Vec3& target, CAITeamGetLOSAction* teamLos, CAISoldier* firstSoldier,
               uint16_t index, bool b0, const scene::Vec3* pos, bool b1, bool b3, int posture, float cosine,
               bool b8, bool b9, bool b10, bool b11, bool b12, bool b13);
    void MidSetup() override;
    bool Update(float dt) override;
    // 0x25e4f8: whether the soldier can fire at the target from `p` (`mates`: also the predicted teammates' fire
    // lines; `fallback`: the answer when a line test fails); `posture` = the TIdlePosture to take there
    bool PosValid(const scene::Vec3& p, bool mates, bool fallback, int* posture);
    bool FindPos(scene::Vec3* out, int* posture);                     // 0x25f140
    bool BringUpRear(scene::Vec3* pos, scene::Vec3* facing);          // 0x2601a0

    CAISoldier* soldier = nullptr;      // +0x24
    CAIAction* pathAction = nullptr;    // +0x28 (BringUpRear's path action)
    scene::Vec3 target;                 // +0x2c
    scene::Vec3 pos;                    // +0x38 (where the soldier measures from: his place at MidSetup)
    CAITeamGetLOSAction* teamLos = nullptr;  // +0x44
    CAISoldier* firstSoldier = nullptr; // +0x48
    float index = 0;                    // +0x4c (the place in the order when there is a first soldier)
    scene::Vec3 firstPos;               // +0x50 (the first soldier's place)
    scene::Vec3 pos5c, dir68;           // +0x5c (bit 4), +0x68 (bit 5)
    int movePosture = 0;                // +0x74
    int stopPosture = 3;                // +0x78
    scene::Vec3 facing;                 // +0x7c
    float desync = 0;                   // +0x88 (CAISoldier::CalcDesyncTime)
    float cosine = 0;                   // +0x8c
    uint32_t bits = 0;                  // +0x90 (7: in place, the rest the Setup flags)
};

}  // namespace fsw::game
