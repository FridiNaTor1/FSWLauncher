#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CBoxTrigger : public CTriggerExpression {
public:
    CBoxTrigger(const CBoxTrigger &) = default;
    CBoxTrigger(CRC);
    CBoxTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CRC);
    CBoxTriggerParser *GetParserData();
    float GetHeightDiff(const ZeroVector3 &vPos);
    bool PointInside(const ZeroVector3 &pos, CAIActor *pActor);
    const CBoxTriggerParser *GetScriptData() const;
    virtual uint32_t HashState() const override;
    virtual void AddActiveRef() override;
    virtual void RemActiveRef() override;
    virtual int AddPassiveRef() override;
    virtual int RemPassiveRef() override;
    void SetParser(CRC);
    bool CheckFaction();
    bool CheckGroup(bool bWholeGroup);
    bool CheckCharacter();
    bool CheckVehicle();
    bool CheckBuddyTeamWildcard(bool bWholeGroup);
    int GetBuddyTeamSize();
    bool IsBuddyTeamWildcard();
    bool IsInBuddyTeam(CAIActor *pActor);
    void GetBuddyTeamSoldiers(ZeroList<CAISoldier *> *teams, int *GDefSize);
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual CCore *GetCore() const override;
    virtual const ZeroList<CCore *> &GetCoreList() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CBoxTrigger &operator=(const CBoxTrigger &) = default;

    CAreaTriggerData *_pData;
    CTriggerParser *_pScriptData;
    CRC _cParserName;
    EntityID _kID;
    ZeroList<CCore *> _coreList;
    CRC _cTargetType;
    CRC _cTargetName;
    CCore *_pTargetCore;
    static const CRC _crcTrigger;
};

}  // namespace fswth
