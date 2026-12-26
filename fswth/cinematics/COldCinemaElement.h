#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

enum TCinemaIdlePosture : int {
    CINEMA_IDLE_NONE, CINEMA_IDLE_KNL = -383244325, CINEMA_IDLE_KNL_SIGHT = -935435049, CINEMA_IDLE_STD = -427548571,
    CINEMA_IDLE_STD_SIGHT = -484981576, CINEMA_IDLE_KNL_RADIO = -806109420, CINEMA_IDLE_KNL_RADIO_LISTEN = 309653034,
    CINEMA_IDLE_STD_RADIO = -455467141, CINEMA_IDLE_STD_RADIO_LISTEN = 47810407, CINEMA_IDLE_STD_ATTN = 1041004290,
    CINEMA_IDLE_KNL_MAP = 1298817481, CINEMA_IDLE_AID = -174356177, CINEMA_IDLE_FIX_LOW = -630759332,
    CINEMA_IDLE_FIX_MID = 2134609620, CINEMA_IDLE_FIX_HIGH = 173839967, CINEMA_IDLE_KNL_SIGHT_OC = -167434212,
    CINEMA_IDLE_KNL_SIGHT_OC_L = -1555644118, CINEMA_IDLE_KNL_SIGHT_OC_R = -740705712,
    CINEMA_IDLE_STD_SIGHT_OC = 660720619, CINEMA_IDLE_STD_SIGHT_OC_L = -23945350,
    CINEMA_IDLE_STD_SIGHT_OC_R = -1911692288, CINEMA_IDLE_STD_TAGGED = 416224428, CINEMA_IDLE_RECOVER = -1724252676,
};
enum TCinemaMovePosture : int {
    CINEMA_MOVE_NONE, CINEMA_MOVE_WLK = -764943928, CINEMA_MOVE_RUN = -1961325147, CINEMA_MOVE_RSH = 1950908337,
    CINEMA_MOVE_RSH_SIGHT = -277582736, CINEMA_CIV_MOVE_COVER = 1228460052, CINEMA_MOVE_WLK_TAGGED = 1751076023,
    CINEMA_MOVE_TELEPORT = 970583552, CINEMA_MOVE_TELEPORT_DROP_BODY = 1778820383,
};

class COldCinemaElement {
public:
    enum TBlock : int {
        BLOCK_IN, BLOCK_BEGIN, BLOCK_END,
    };

    COldCinemaElement(const COldCinemaElement &) = default;
    COldCinemaElement(char *pCue, CAIVOSubscriber::TWildcard wild, CAISoldier *pSoldier, char *pAnim, char *pGhost,
            int time, float fDelay, COldCinemaElement::TBlock block, bool bPause, CRC, bool, float, float);
    ~COldCinemaElement();
    COldCinemaElement &operator=(const COldCinemaElement &) = default;

    char _CueName[128];
    CAIVOSubscriber::TWildcard _Wildcard;
    CAISoldier *_pSoldier;
    char _GhostName[128];
    char _SecondParam[128];
    int _TimeIndex;
    float _fDelay;
    COldCinemaElement::TBlock _Block;
    bool _bPause;
    CRC _cMTR;
    bool _bMTR;
    TCinemaIdlePosture _Idle;
    TCinemaMovePosture _Move;
    char _MoveEndPosture[128];
    float _fShake;
    float _fShakeTime;
};

}  // namespace fswth
