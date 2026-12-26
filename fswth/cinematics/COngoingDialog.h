#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIOrator.h"
#include "fswth/cinematics/CCinemaElement.h"
#include "fswth/cinematics/CIncidentalCinematic.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CDialogEvent : public CIncidentalCinematic {
public:
    CDialogEvent(const CDialogEvent &) = default;
    CDialogEvent(CIncidentalCinematicSetup *pSetup);
    void Setup(CRC, float, float);
    virtual CDialogEvent *GetDialogEvent() override;
    void AddUnrequired(CCinemaCRCParam &);
    void ClearUnrequired();
    ZeroList<CCore *> &RemoveUnreqActors(ZeroList<CCore *> &coreList);
    float GetDelay(float);
    bool InState(float fMinStateTime);
    bool InRange(bool bUseCamera);
    bool CanBeSaid(CCore *pViewed, float fMinStateTime);
    CDialogEvent &operator=(const CDialogEvent &) = default;

    float _Delay;
    CAIOrator::TVOState _State;
    float _fStateTime;
    ZeroList<CCinemaCRCParam> _UnrequiredActorList;
};

class COngoingDialog {
public:
    COngoingDialog(const COngoingDialog &) = default;
    COngoingDialog(CRC, float, float);
    ~COngoingDialog();
    void Update(float dt);
    void AddEvent(CDialogEvent *);
    bool IsEmpty();
    int GetID();
    CRC GetFireTeam();
    float GetMinStateTime();
    float GetMinDelay();
    void SetPlayingCinematic(int);
    int GetPlayingCinematicID();
    static void SetMaxID(int);
    static int GetMaxID();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void TypeLoad(CBitStream *pStream);
    void TypeSave(CBitStream *pStream);
    void SavePtrs(CBitStream *pStream);
    void LoadPtrs(CBitStream *pStream);
    COngoingDialog &operator=(const COngoingDialog &) = default;

    ZeroList<CDialogEvent *> _Dialog;
    CRC _cFireTeam;
    float _fMinStateTime;
    float _fMinDelay;
    float _fTimeSinceLastPlay;
    float _fBackupTime;
    int _ID;
    int _PlayingCinematicID;
    static int _MaxID;
};

}  // namespace fswth
