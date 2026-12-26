#pragma once
#include "fswth/fwd.h"
#include "fswth/cinematics/CIncidentalCinematic.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

enum CinemaIdleChooser : int {
    IDLE_CHOOSE_RANDOM_NO_REPEATS, IDLE_CHOOSE_RANDOM_WITH_REPEATS, IDLE_CHOOSE_SEQUENTIAL,
    IDLE_CHOOSE_RANDOM_BOOKEND_START, IDLE_CHOOSE_RANDOM_BOOKEND_END, IDLE_CHOOSE_RANDOM_BOOKEND_BOTH,
};

class CIdleCinematic : public CIncidentalCinematic {
public:
    CIdleCinematic(const CIdleCinematic &) = default;
    CIdleCinematic(CIncidentalCinematicSetup *pSetup, float fMinIdleDelay, float fMaxIdleDelay,
            CinemaIdleChooser idleChooser, int numReps);
    virtual ~CIdleCinematic();
    virtual void Update(float dt) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CIdleCinematic *GetIdleCinematic() override;
    CinemaIdleChooser GetIdleChooser();
    bool HasBookendStart();
    bool HasBookendEnd();
    virtual void Finish() override;
    void NewIdle();
    void ChooseRandomNoRepeats(bool bSkipFirst, bool bSkipLast);
    CIdleCinematic &operator=(const CIdleCinematic &) = default;

    bool _bFirst;
    bool _bNeedBookendFinish;
    int _numReps;
    float _fMinIdleDelay;
    float _fMaxIdleDelay;
    CinemaIdleChooser _idleChooser;
    float _fDelay;
    ZeroList<int> _AlreadyUsedIdles;
    int _currIdle;
};

}  // namespace fswth
