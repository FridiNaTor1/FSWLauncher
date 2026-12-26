#include "fswth/cinematics/COldCinemaElement.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/libraries/zero/ZeroCRC.h"

#include <cstring>
#include <strings.h>

namespace fswth {

COldCinemaElement::COldCinemaElement(char *pCue, CAIVOSubscriber::TWildcard wild, CAISoldier *pSoldier, char *pAnim,
        char *pGhost, int time, float fDelay, COldCinemaElement::TBlock block, bool bPause, CRC cMTR, bool bMTR,
        float fShake, float fShakeTime)
    : _CueName{}, _Wildcard(wild), _pSoldier(pSoldier), _GhostName{}, _SecondParam{}, _TimeIndex(time),
      _fDelay(fDelay), _Block(block), _bPause(bPause), _cMTR(cMTR), _bMTR(bMTR), _Idle(CINEMA_IDLE_NONE),
      _Move(CINEMA_MOVE_NONE), _MoveEndPosture{}, _fShake(fShake), _fShakeTime(fShakeTime) {
    if (strcmp(pCue, "none") != 0)
        strncpy(_CueName, pCue, sizeof(_CueName) - 1);
    if (strstr(pAnim, "IDLE"))
        _Idle = static_cast<TCinemaIdlePosture>(CRC(pAnim).crc);
    if (strstr(pAnim, "MOVE")) {
        const size_t split = strcspn(pAnim, " : ");
        if (split < strlen(pAnim)) {
            strncpy(_MoveEndPosture, pAnim + split + 3, sizeof(_MoveEndPosture) - 1);
            pAnim[split] = '\0';
        }
        _Move = static_cast<TCinemaMovePosture>(CRC(pAnim).crc);
    } else if (strcasecmp(pAnim, "none") != 0) {
        strncpy(_SecondParam, pAnim, sizeof(_SecondParam) - 1);
    }
    if (pGhost)
        strncpy(_GhostName, pGhost, sizeof(_GhostName) - 1);
}

COldCinemaElement::~COldCinemaElement() {}

}  // namespace fswth
