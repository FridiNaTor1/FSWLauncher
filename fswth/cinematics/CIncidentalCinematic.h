#pragma once
#include "fswth/fwd.h"
#include "fswth/cinematics/CCinemaElement.h"
#include "fswth/cinematics/CCinematic.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CIncidentalCinematic : public CCinematic {
public:
    CIncidentalCinematic(const CIncidentalCinematic &) = default;
    CIncidentalCinematic(CIncidentalCinematicSetup *pSetup);
    virtual ~CIncidentalCinematic();
    virtual bool Load() override;
    void LoadActors();
    virtual bool UsesCamera() override;
    virtual CIncidentalCinematic *GetIncidental() override;
    bool FirstUpdate();
    virtual void Update(float dt) override;
    void AddUpdatingElement(CCinemaPlayElement *pElem, bool bIgnoreConditional);
    void RemoveUpdatingElement(CCinemaPlayElement *);
    ZeroList<CCinemaCRCParam> &GetActorList();
    ZeroList<CCore *> &GetActorListCores(ZeroList<CCore *> &outList);
    CCore *FindCore(CCinemaCRCParam, bool);
    CAITeam *FindTeam(CRC, bool);
    ZeroList<CCore *> &GetCoreOrTeam(CCinemaCRCParam, ZeroList<CCore *> &);
    bool AreActorsBusy();
    bool AreActorsThreatened();
    bool AreActorsIdle();
    void InterruptVO();
    void KillWithPriority();
    virtual void Kill() override;
    virtual void Finish() override;
    virtual bool TriggerEvent(CRC) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void TypeSave(CBitStream *pStream);
    void TypeLoad(CBitStream *pStream);
    void SavePtrs(CBitStream *pStream);
    void LoadPtrs(CBitStream *pStream);
    TCinDataType GetDataType(CRC);
    TIdlePosture GetEndAnimation(CHuman *pHuman);
    CIncidentalCinematic &operator=(const CIncidentalCinematic &) = default;

    CIncidentalCinematicSetup *_pSetup;
    CTimeLineData _TimeLine;
    ZeroList<CCinemaPlayElement *> _UpdatingElementList;
    ZeroList<CCinemaCRCParam> _ActorList;
    ZeroList<CCore *> _ActorsWithControllersChangedList;
    bool _bFirstTry : 1;
    bool _bSecondTry : 1;
};

}  // namespace fswth
