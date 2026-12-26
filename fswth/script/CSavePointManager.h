#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/UIMesh.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CSavePoint {
public:
    enum TState : int {
        NONE, ENTERED, PROXIMITY, REQUESTED, WAIT,
    };

    void Enable(bool bEnable);
    void SetState(CSavePoint::TState state);
    void SetTime(short time);
    bool IsEnabled();
    CSavePoint::TState GetState();
    short GetTime();
    CBoxTrigger *GetBoxTrigger();
    float GetProximityTime();
    CSavePoint(const CSavePoint &) = default;
    CSavePoint(CRC, CRC, CBoxTrigger *, bool);
    ~CSavePoint();
    CSavePoint &operator=(const CSavePoint &) = default;

    CRC _cName;
    CRC _cBoxTrigger;
    CBoxTrigger *_pBox;
    bool _bEnabled;
    short _time;
    CSavePoint::TState _state;
    float _effectTime;
    float _proximityTime;
};

class CSavePointManager {
public:
    static CSavePointManager &Get();
    void Initialize();
    void Shutdown();
    void Update(float dt);
    void Render();
    void Submit(ZeroCamera *pCam);
    bool AddSavePoint(CRC, CBoxTrigger *, bool, CRC);
    void RemoveAllSavePoints();
    CSavePoint *GetSavePoint(const ZeroVector3 &pos, bool bExpanded);
    CSavePoint *GetSavePoint(CRC);
    CSavePoint *GetCurrentSavePoint();
    int GetCurrentSavePointID();
    void SetCurrentSavePointID(int id);
    CRC GetCurrentSavePointName();
    CRC GetSavePointName(int time);
    void SavePointUsed();
    void SavePointNotUsedAfterAll_Sorry();
    ZeroList<CSavePoint *>::Iterator GetFirst();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void SetCurrentSavePoint(CSavePoint *);
    void DisableSavePoints();
    void DeactivateAllSavepoints();
    CSavePointManager();
    ~CSavePointManager();

    bool _bInitialized;
    ZeroList<CSavePoint *> _savepoints;
    int _SavePointsUsed;
    CSavePoint *_CurrentSavePoint;
    float _effectTime;
    bool _bDisabled;
    CUIAnimMesh _SavepointMesh;
    ZeroObject *_pMeshSavepoint;
};

}  // namespace fswth
