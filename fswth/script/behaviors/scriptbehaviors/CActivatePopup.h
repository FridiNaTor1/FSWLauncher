#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CActivatePopup : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivatePopup();
    virtual void OnActivate(bool Activated) override;
    bool OnDeactivate();
    bool OnEnd();
    bool OnDelay();
    bool OnReallyActivate();
    bool OnBackToStart();
    static bool Show();
    static int GetImageCount();
    static CRC GetImage(int image);
    static const wchar *GetText();
    static void ClearAllPopups(bool bRespectAlwaysDisplay);
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ParseLine(const char *token, char *buf) override;

    CRC _cText;
    CRC _cImage;
    CRC _cImage2;
    CRC _cImage3;
    CRC _cEndTrigger;
    bool _bUseEndTimer;
    float _fEndTime;
    float _fDelay;
    bool _bAlwaysDisplay;
    static CActivatePopup *pCurrent;
};

}  // namespace fswth
