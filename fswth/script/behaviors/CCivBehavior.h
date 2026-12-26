#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CCivBehavior : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual bool Setup() override;
    virtual void OnActivate(bool bActivated) override;
    CCivBehavior();
    virtual ~CCivBehavior();
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual void AttachCivilian(CCore *pCore);
    virtual void DetachCivilian(CCore *pCore);
    bool AllowsEmotions();
    bool AllowsReactions();
    virtual CCivIdle *GetCivIdle();
    virtual bool HasCustomThreatMask();
    virtual int GetCustomThreatMask();
    bool IsDisruptable();
    bool Start();
    virtual bool Finished(ScriptID);
    virtual bool Finished() override;
    CTrigger GetIdle();
    CTrigger GetAllIdle();
    CTrigger GetBusy();
    CTrigger GetAllBusy();
    int GetEntityCount();
    CCivilianCore *GetEntity(int i);
    CEntityScript *GetEntityScript(int i);
    CHumanScript *GetHumanScript(int i);
    CCivilianScript *GetCivilianScript(int i);
    int GetIndex(CRC);

    CRC _crcName;
    int _EntityCount;
    CCivilianCore **_pEntity;
    bool _bEmotions;
    bool _bReactions;
    bool _bDisrupt;
};

}  // namespace fswth
