#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CDefaultScript : public CScript {
public:
    struct Attacker {
        CRC _cName;
        bool _bUseCinematic;
        CRC _cCinematic;
        CRC _cText;
        float _fDelay;
    };
    typedef ZeroList<CDefaultScript::Attacker> AttackerList;

    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CDefaultScript();
    virtual ~CDefaultScript();
    static CDefaultScript &Get();
    void AddAttacker(const CDefaultScript::Attacker &);
    const CDefaultScript::Attacker *FindAttacker(const CRC);
    void RemoveAttacker(const CRC);
    void SetEndGameInfo(bool, CRC, CRC, float);
    void GetEndGameInfo(bool &, CRC &, CRC &, float &);
    bool HasGameBeenSaved();
    void Win(const char *sNextLevel);
    void Win();
    void EndGame(CRC, CRC, int, float, CCore *, const ZeroList<CRC> &, CRC, bool);
    virtual bool Setup();
    virtual void OnActivate(bool Activated) override;
    virtual CLoadSave::TSaveLoadError IsReadyToSave() override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool OnOuttro();
    virtual bool OnLose();
    void KillLose();
    virtual bool OnStop();
    virtual bool OnReturnControl();
    virtual bool OnIntro();
    virtual bool OnNeedAid();
    void Treated(CHumanScript *pScript);
    void NoAid(CHumanScript *pScript);
    void KillNoAid();

    bool _bUseCinematic;
    CRC _cCinematic;
    CRC _cText;
    float _fDelay;
    ZeroList<CDefaultScript::Attacker> _AttackerList;
    CTrigger _tLoseTrigger;
    CTrigger _tManDownTrigger;
    CAISoldier *_pDownedSoldier;
    int _nNumMenDown;
    bool _bGameHasBeenSaved;
    CRC _crcFailureSound;
    bool _bWon;
    CRC _cNextLevel;
    int _MaxDown;
    int _MaxDead;
    ZeroList<EntityID> _DownedList;
    ZeroList<EntityID> _DeadList;
    static CDefaultScript *singleton;
};

extern bool g_bMissionFailedAndMessageBoxPending;
extern CRC crcMissionSuccess;

}  // namespace fswth
