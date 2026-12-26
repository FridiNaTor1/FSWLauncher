#pragma once
#include "fswth/fwd.h"
#include "fswth/cinematics/CEventAnimSetPtr.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/behaviors/CCivBehavior.h"

namespace fswth {

class CCivConversation : public CCivBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual bool Setup() override;
    virtual void OnActivate(bool bActivated) override;
    void MoveToConversation(int i);
    virtual bool OnSpeak();
    virtual bool OnRespond();
    CCivConversation();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual void AttachCivilian(CCore *pCore) override;
    virtual void DetachCivilian(CCore *pCore) override;

    unsigned char _State;
    unsigned char _Talker;
    CLocator *_pPoint;
    CRC _cPointName;
    CEventAnimSetPtr _EventAnimSet;
};

extern char *s_sSpeechs[7];
extern char *s_sResponses[4];

}  // namespace fswth
