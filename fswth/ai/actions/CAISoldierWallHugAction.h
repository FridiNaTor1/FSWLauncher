#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum TMovePosture : int {
    MOVE_TELEPORT_DROP_BODY = -2, MOVE_TELEPORT, MOVE_WLK, MOVE_RUN, MOVE_WLK_TAGGED, MOVE_WLK_CARRY, MOVE_RSH_CARRY,
    MOVE_RSH_SIGHT_60, MOVE_RSH_SIGHT_90, MOVE_RSH_SIGHT_120, MOVE_RSH_SIGHT_180, MOVE_RSH_SIGHT_240,
    MOVE_RSH_SIGHT_270, MOVE_RSH_SIGHT_300, MOVE_RSH_SIGHT, MOVE_RSH, MOVE_RSH_SLOW, MOVE_DRAG, SLD_MOVE_POSTURES,
    CIV_MOVE_COVER = 2, CIV_MOVE_WLK_SORROW, CIV_MOVE_POSTURES,
};

class CAISoldierWallHugActionSetup : public CAIActionSetup {
public:
    CAISoldierWallHugActionSetup(const CAISoldierWallHugActionSetup &) = default;
    CAISoldierWallHugActionSetup(CAISoldier &SoldierAI, ZeroVector3 &Target, ZeroVector3 &FinalDir,
            CAICellEdge *pDestEdge, float HugDistance, TMovePosture Posture, TIdlePosture FinalPosture,
            ZeroList<ZeroVector3> *pPrefixList, CAIActionHandle *pTeamAction, CAICellEdge *pStartEdge,
            bool bForceAllEdges, bool bAutoShift, bool *pForceDir, bool bUsePorcupineRush);
    CAISoldierWallHugActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierWallHugActionSetup &operator=(const CAISoldierWallHugActionSetup &) = default;

    CAISoldierWallHugAction *_pType{};
    ZeroVector3 _Target{};
    ZeroVector3 _FinalDir{};
    CAICellEdge *_pStartEdge{};
    CAICellEdge *_pDestEdge{};
    float _HugDistance{};
    TMovePosture _Posture{};
    TIdlePosture _FinalPosture{};
    ZeroList<ZeroVector3> _PrefixList{};
    CAIActionHandle _TeamAction{};
    bool _bForceDir{};
    union {
        struct {
            unsigned int _bForceAllEdges : 1;
            unsigned int _bAutoShift : 1;
            unsigned int _bUsePrefixList : 1;
            unsigned int _bUseForceDir : 1;
            unsigned int _bUsePorcupineRush : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAISoldierWallHugAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierWallHugActionSetup *pSetup);
    virtual bool Begin() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    TMovePosture ChoosePorcupineRush(bool bHiV);

    CAISoldierWallHugActionSetup _Data{};
    static CRC _TypeName;
};

}  // namespace fswth
