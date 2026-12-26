#pragma once
#include <utility>
#include <vector>
#include "fswth/fwd.h"
#include "fswth/cinematics/CCinematic.h"
#include "fswth/libraries/zero/ZeroArray.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMessages.h"

namespace fswth {

class CCutscene {
public:
    virtual ~CCutscene() = default;
    virtual bool UsesCamera();
};

class CCinematicGrave {
public:
    CRC _cName;
    bool _bWasKilled : 1;
    bool _bPlayedAnything : 1;
    int _uniqueID;
};

struct RuleIdle {
    CRC name;
    CRC parent;
    CRC inTransition;
    CRC outTransition;
    CRC headTweak;
};

struct RuleTrigger {
    CRC name;
    CRC inIdle;
    CRC outIdle;
};

struct OngoingDescriptor {
    CRC state;
    float time;
    float delay;
    short required;
    short unrequired;
};

class CCinematicManager {
public:
    ~CCinematicManager();
    CCinematicManager();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void UpdateNowPlaying(float dt);
    void UpdateQueued(float dt);
    void UpdateOngoing(float dt);
    void UpdateLoading(float dt);
    void UpdateLateKill(float dt);
    int StartIncidentalCinematic(CIncidentalCinematicSetup *pSetup);
    int StartIdleCinematic(CIncidentalCinematicSetup *pSetup, float fMinIdleDelay, float fMaxIdleDelay,
            CinemaIdleChooser idleChooser, int numReps);
    int GetUniqueID();
    bool NetActivateCinematic(int uniqueID);
    bool LoadCinematicData(CCinematic *pNewCine, bool bChapterSpecific);
    void QueueCinematic(CCinematic *pNewCine);
    void ResetCameraValues();
    void SetCineractiveMode(bool bMode);
    bool IsCineractiveMode();
    void DisableKillCam(bool bDisable);
    void Continue(int uniqueID);
    void Pause(int uniqueID);
    bool IsPaused(int uniqueID);
    void KillCinematic(int uniqueID);
    void KillAllCinematics();
    bool IsKillCamPlaying();
    bool IsKillCamPlayingOrAboutToPlay();
    void SetCinematicDebug(bool);
    void RestrictOrders(ZeroList<CCore *> &ActorList, bool bRestrict);
    void CheckOrderForInterrupt(CAITeam *pTeam);
    void EnableAnimations(bool);
    bool AreAnimationsEnabled();
    bool IsInAnyNowPlayingCinematics(CCore *pCore);
    void ConsoleSetup();
    static void ConsoleProcess(CRC);
    bool TriggerEvent(CRC);
    bool IsFading();
    float GetFadeTime();
    void FadeIn(float fTime);
    void FadeOut(float fTime);
    void FadeSet(float fFade);
    void DarkenScreen(unsigned char alpha, float fTime);
    void UpdateFade(float fDelta);
    void RenderFade(ZeroCamera *pCamera);
    bool AreBordersDrawing();
    bool AreBordersFullOpen();
    void EnableBorders(bool bAnimate, ZeroColor, bool, bool);
    void DisableBorders(bool bAnimate);
    void UpdateBorders(float fDelta);
    void RenderBorders(ZeroCamera *pCamera);
    int CountCoveredLines(int nHeight) const;
    float GetBorderShare() const;
    void EnableSepia();
    void DisableSepia();
    void EnableInterfaces(bool bInterface);
    void EnableMotionBlur(float FadeTime);
    void DisableMotionBlur(float FadeTime);
    void EffectsUpdate(float dt);
    void Render(ZeroCamera *pCamera);
    static CCinematicManager &Get();
    TIdlePosture GetSoldierIdle(CRC);
    TMovePosture GetSoldierMove(CRC);
    ZeroID GetID();
    ZeroMsgGroup &GetMsgGroup();
    bool IsDone(int uniqueID);
    bool AreAnyCinematicsPlayingWithName(CRC);
    bool AreAnyCinematicsPlaying();
    void ShowCinematicText();
    AnimationSet *FindCustomAnimSet(bool bCivilian, CRC);
    CCinematic *FindPlayingCinematic(int uniqueID);
    CCinematic *FindPlayingOrQueuedCinematic(CRC, ZeroList<CCinematic *> **);
    CCinematic *FindPlayingOrQueuedCinematic(int uniqueID, ZeroList<CCinematic *> **pListWeAreIn);
    bool PlayingOrQueuedCinematicExists(CRC) const;
    bool AreControlsLocked(CAITeam *pTeam);
    void BlackoutCut();
    void SetInCinematicSpace(CAISoldier *pSoldier, bool bInSpace);
    int NumSoldiersInCinematicSpace();
    void CacheCinFiles(bool common);
    void AddOngoingDialog(COngoingDialog *);
    void DeleteOngoingDialog(int dialogID);
    bool HasOngoingDialog(int dialogID);
    void AddGrave(CCinematicGrave *);
    bool WasCinematicKilled(int uniqueID);
    bool DidCinematicPlayAnything(int uniqueID);
    RuleIdle *FindSldRuleIdle(CRC);
    RuleTrigger *FindSldRuleTrigger(CRC);
    RuleIdle *FindCivRuleIdle(CRC);
    RuleTrigger *FindCivRuleTrigger(CRC);
    const OngoingDescriptor *GetOngoing(CRC);
    // Of all lines of the level's and the common scenes: how many pictures of a mouth each has
    std::vector<std::pair<CRC, int>> GetMouths();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CCinematic *RecreateByType(CBitStream *pStream, bool bFinishLoading);
    void TypeLoad(CBitStream *pStream);
    void TypeSave(CBitStream *pStream);
    void Load(CBitStream *pStream);
    void Save(CBitStream *pStream);
    void RemoveCinematic(CCinematic *pRemove);
    bool SetupIncidentalCinematic(CIncidentalCinematic *pNewCine);
    int StartIdleOrIncidentalCinematic(CIncidentalCinematic *pNewCine);

    ZeroList<CCinematic *> _LoadingCinematics;
    ZeroList<CCinematic *> _NowPlayingCinematics;
    ZeroList<CCinematic *> _QueuedCinematics;
    ZeroList<CCinematic *> _LateKillCinematics;
    ZeroList<COngoingDialog *> _OngoingDialogList;
    ZeroList<CCinematicGrave *> _DeadCinematics;
    CCutscene *_Cutscene;
    CKillCam *_KillCam;
    RuleIdle *_SldRuleIdle;
    int _SldRuleIdleCount;
    RuleTrigger *_SldRuleTrigger;
    int _SldRuleTriggerCount;
    RuleIdle *_CivRuleIdle;
    int _CivRuleIdleCount;
    RuleTrigger *_CivRuleTrigger;
    int _CivRuleTriggerCount;
    char *_OngoingDesc;
    bool _bSetInvincible;
    bool _bCineractiveMode;
    bool _bCinematicDebug;
    bool _bEnableAnimations;
    int _soldiersInCinematicSpace;
    int _uniqueIDCounter;
    ZeroID _zID;
    ZeroMsgGroup _MsgGroup;
    float _Border;
    float _BorderDelta;
    float _Fade;
    float _FadeTime;
    int _BlackoutFrames;
    bool _bIsDarkened;
    unsigned char _DarknessLevel;
    float _fDarkenTime;
    ZeroArray<CinDescriptor> _CommonTOC;
    ZeroArray<CinDescriptor> _ChapterTOC;
    ZeroDirectStream *_CommonCIN;
    ZeroDirectStream *_ChapterCIN;
    void *_ChapterSoundData;
    void *_CommonSoundData;
    static const ZeroColor s_DefaultMovieColor;
};

class CIncidentalCinematicSetup {
public:
    CIncidentalCinematicSetup(const CIncidentalCinematicSetup &) = default;
    CIncidentalCinematicSetup(CCore *pRoot, CRC, bool, bool, bool, bool, bool, bool, bool, bool, bool, bool, bool,
            float, bool, char, bool);
    CIncidentalCinematicSetup &operator=(const CIncidentalCinematicSetup &) = default;

    CCore *_pRoot;
    CRC _cinematicCRC;
    float _fWaitForIdle;
    char _LateKill;
    bool _bCinematicMode : 1;
    bool _bChapterSpecific : 1;
    bool _bWaitForPlayerOnTeam : 1;
    bool _bWaitForPlayerOnRoot : 1;
    bool _bForceCameraToRoot : 1;
    bool _bRestrictOrders : 1;
    bool _bInterruptOnOrder : 1;
    bool _bPriority : 1;
    bool _bLowPriority : 1;
    bool _bInterruptVO : 1;
    bool _bNoThreatTrigger : 1;
    bool _bAllowBoredom : 1;
    bool _bStartInstant : 1;
};

}  // namespace fswth
