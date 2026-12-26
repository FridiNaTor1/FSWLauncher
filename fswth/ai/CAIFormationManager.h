#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAIFormationManager {
public:
    enum TFormationType : int {
        NONE, FILE_LEADERMIDDLE, FILE_LEADERFRONT, FILE_WINDOW, VEE, LANDING, CORNERFIRE, BODY, CUSTOM, ROOM,
        FORMATIONCOUNT,
    };
    enum : int {
        FLAGS_NONE,
    };

    void Setup();
    void Cleanup();
    static CAIFormationManager &Get();
    void GetStandardOffset(ZeroVector3 &outVector, int type, unsigned short positionIndex, const ZeroVector3 &dir,
            bool bFlipped);
    CAIFormationManager::TFormationType ChooseFormationType(CAICellmap::TPosCode posCode);
    bool ComputeFormation(CAIManager::ActionData *pActionData, CAITeam *pTeam, CAIFormation &outFormation);

    ZeroVector3 _offsetPatterns[10][5];
    unsigned char _Flags[10];
};

}  // namespace fswth
