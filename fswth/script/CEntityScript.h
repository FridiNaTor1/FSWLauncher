#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/main/Messages.h"
#include "fswth/script/CScript.h"

namespace fswth {

struct CScriptDescriptor {
    CRC name;
    CAIActor *actor;
    bool active;
};

class CEntityScript : public CScript {
public:
    enum ControllerType : int {
        CONTROLLER_HUMAN, CONTROLLER_COMPUTER, CONTROLLER_SCRIPT,
    };

    CEntityScript();
    virtual ~CEntityScript();
    virtual void InitInstance(const CScriptDescriptor *pDesc) override;
    EntityID GetMe();
    static ZeroVector3 GetPosition(EntityID);
    virtual ZeroVector3 GetPosition() = 0;
    static ZeroVector3 GetFacing(EntityID);
    virtual ZeroVector3 GetFacing() = 0;
    static EntityID FindEntityIDByCRC(CRC);
    static EntityID FindEntityIDByKey(unsigned int);
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool HasActor() const;
    void SetActor(CAIActor *pActor);
    CAIActor &GetActor();
    CCore *GetCore() const;
    static CEntityScript *FindEntityScriptByID(EntityID);
    static EntityID FindEntityIDByActor(const CAIActor *pActor);
    ZeroMsgHandlerResult HandleMsg(MGetEntity &, const ZeroMsgInfo &);
    CEntityScript::ControllerType GetController();
    virtual bool SetController(CEntityScript::ControllerType newType);
    virtual void PauseAI();
    virtual void UnpauseAI();
    void InitData();

    ZeroMsgHandler<CEntityScript,MGetEntity> _MGetEntity;
    CEntityScript::ControllerType _eController;
    CAIActor *_pActor;
};

extern const float WAYPOINT_VERTICAL_DIST;

}  // namespace fswth
