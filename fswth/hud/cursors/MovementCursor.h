#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/UIMesh.h"
#include "fswth/hud/hud_util/UIMeshTrails.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/local_players.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

enum TCursorType : int {
    MOVEMENT_CURSOR_TYPE, WALL_CURSOR_TYPE, CORNER_CURSOR_TYPE, DOOR_CURSOR_TYPE, WINDOW_CURSOR_TYPE,
    COVER_CURSOR_TYPE, STAIRS_CURSOR_TYPE, WALL_BREACHABLE_CURSOR_TYPE, BREACH_DOOR_CURSOR_TYPE,
    CLIMB_STAIRS_CURSOR_TYPE, BODY_CURSOR_TYPE, SECURE_CURSOR_TYPE, AID_CURSOR_TYPE, CASEVAC_CURSOR_TYPE,
    AMMO_CURSOR_TYPE, CASEVAC_AMMO_CURSOR_TYPE, INTERACT_CURSOR_TYPE, SAVE_POINT_CURSOR_TYPE, TEMP_NO_GO_CURSOR_TYPE,
    PERM_NO_GO_CURSOR_TYPE, NUM_CURSOR_TYPES,
};

class CMovementCursor {
public:
    enum : int {
        MAX_CONSTRAINT_TRIGGERS = 8, MAX_DESTINATION_MARKERS = 4, MAX_EXIT_TRIGGERS = 100,
        MAX_TEMP_NO_GO_TRIGGERS = 100, MAX_PERM_NO_GO_TRIGGERS = 100, MAX_CINEMA_TRIGGERS = 100,
        MAX_TARGET_TRIGGERS = 100, MAX_INTERACTIONS = 100, MAX_SAVE_POINTS = 16,
    };
    enum TActiveState : int {
        INACTIVE_ACTST, MOVEMENT_ACTST, LOCKED_ACTST, RELEASABLE_ACTST,
    };
    enum TCursorMode : int {
        MODE_MOVEMENT, MODE_TARGET,
    };
    enum TOffscreen : int {
        ONSCREEN, OFFSCREEN_LEFT, OFFSCREEN_RIGHT,
    };
    struct CPortalInfo;
    struct CCursorManualTrigger;
    struct CLocationData;
    struct CUseObject;
    struct CLiveMarker;
    struct CIconInfo;
    class CProceduralMesh;
    struct CInteraction;
    struct CPortalInfo {
        bool _bIsPortal;
        CAICellEdge *_pEdge;
    };
    struct CCursorManualTrigger {
        CBoxTrigger *_tBox;
        CRC _cManualTrigger;
    };
    struct CLocationData {
        ZeroVector3 _LogicalPos;
        ZeroVector3 _WorldPos;
        ZeroVector3 _Normal;
        CAICell *_pCell;
    };
    struct CUseObject {
        CUseObject();

        CBaseObject *_pUseObject;
        CBoxTrigger *_pViewArea;
        CBoxTrigger *_pActivateArea;
        float _fObjectRadius;
        float _fViewRadius;
        ZeroVector3 _vCenter;
        bool _bMoveFirst;
    };
    struct CLiveMarker {
        enum : int {
            MAX_MARKERS = 5,
        };

        CLiveMarker();

        ZeroVector3 _Pos[5];
        int _Role[5];
        CAITeamHandle _TeamHandle;
        unsigned int _Sequence;
        BuddyTeam _BuddyTeam;
        unsigned char _NumMarkers;
    };
    struct CIconInfo {
        CIconInfo();
        CIconInfo(const char *MoveText, const char *ActionText, const char *MeshIconFile);
        ~CIconInfo();

        const char *_MoveText;
        const char *_ActionText;
        const char *_MeshIconFile;
    };
    class CProceduralMesh : public CUIAnimMesh {
    public:
        CProceduralMesh(const CMovementCursor::CProceduralMesh &) = default;
        CProceduralMesh();
        ~CProceduralMesh();
        virtual void Submit(ZeroCamera *pCam, ZeroColor);
        virtual void Submit(ZeroCamera *pCam) override;
        bool Load(const char *);
        CProceduralMesh &operator=(const CProceduralMesh &) = default;
    };
    struct CInteraction {
        CRC name;
        CAISoldier *soldier;
        CActivateTalkBubble *script;
    };

    CMovementCursor(const CMovementCursor &) = default;
    CMovementCursor();
    ~CMovementCursor();
    void Init();
    void Update(float dt);
    void Destroy();
    void Submit(ZeroCamera *pCam);
    void LeaveMark();  // the end of Submit; by itself after a step without a picture
    virtual void SubmitCameraRelative(ZeroCamera *pCam);
    CMovementCursor::TActiveState GetActiveState();
    void Clear();
    static void ClearShared();
    void SetActiveState(CMovementCursor::TActiveState NewActiveState, ZeroVector3);
    void SetActiveState(CMovementCursor::TActiveState NewActiveState);
    void SetMode(CMovementCursor::TCursorMode mode);
    CMovementCursor::TCursorMode GetMode();
    ZeroVector3 GetPosition();
    void ForcePosition(const ZeroVector3 &);
    bool UseFormationDir();
    ZeroVector3 GetFormationDir();
    CAICell *GetCell();
    bool IsActive();
    bool IsAtValidPos();
    CCore *GetDeadOrInjured();
    CAISoldier *GetInteract();
    bool IsCASEVAC();
    bool IsAnyCASEVACType();
    TCursorType GetCursorType();
    CMovementCursor::CPortalInfo GetPortalInfo();
    CMovementCursor::TOffscreen GetOffscreen();
    void SetLiveMarkers(const ZeroVector3 *Positions, int ArrayLen, const int *Roles);
    void SetSelectedTeam(CRC);
    CRC GetSelectedTeam();
    void SetFormOrientState(bool);
    void ReacquireSoldierList();
    void AddInteraction(const char *name, CRC, CActivateTalkBubble *);
    void DelInteraction(const char *name);
    void Interact(CAISoldier *pAISoldier);
    bool IsInManualTrigger(const ZeroVector3 &vPos, CAIActor *pActor);
    void AddUseObject(CBaseObject *pObject, float fObjectRadius, float fViewRadius, const ZeroVector3 &vCenter,
            bool bMoveToPos);
    void AddUseObject(CBaseObject *pObject, CBoxTrigger *pActivateArea, CBoxTrigger *pViewArea, bool bMoveToPos);
    void ActivateManualTriggers(const ZeroVector3 &vPos, CAIActor *pActor);
    bool ActivateUseObjects(const ZeroVector3 &vPos, CAIActor *pActor);
    bool ActivateUseObject(int id, const ZeroVector3 &vPos, CAIActor *pActor);
    void AddActivateManualTrigger(CBoxTrigger *box, CRC);
    void AddExitTrigger(CBoxTrigger *box);
    void AddTempNoGoTrigger(CBoxTrigger *box, CRC, bool, bool);
    void AddPermNoGoTrigger(CBoxTrigger *box, CRC, bool);
    void AddCinemaTrigger(CBoxTrigger *box, int cid);
    void AddTargetTrigger(CBoxTrigger *box);
    void RemoveUseObject(CBaseObject *pObject);
    void RemoveExitTrigger(CBoxTrigger *pBox);
    void RemoveTempNoGoTrigger(CBoxTrigger *pBox);
    void RemovePermNoGoTrigger(CBoxTrigger *pBox);
    void RemoveCinemaTrigger(CBoxTrigger *pBox);
    void RemoveTargetTrigger(CBoxTrigger *pBox);
    void RemoveActivateManualTrigger(CBoxTrigger *pBox);
    void LevelComplete(bool complete);
    bool IsNearUseObject(const ZeroVector3 &vPos, CAIActor *pActor);
    bool IsLevelExit(const ZeroVector3 &pos);
    bool IsLevelComplete();
    bool IsTempNoGo(const ZeroVector3 &pos, CRC &crcCinematic, bool &bCommon, CAIActor *pActor);
    bool IsTempNoGo(const ZeroVector3 &pos, CAIActor *pActor);
    bool IsPermNoGo(const ZeroVector3 &pos, CRC &crcCinematic, bool &bCommon, CAIActor *pActor);
    bool IsPermNoGo(const ZeroVector3 &pos, CAIActor *pActor);
    bool IsCinematic(const ZeroVector3 &pos, int &cid, CAIActor *pActor);
    bool IsTargetPos(const ZeroVector3 &pos);
    void SetConstraintTriggers(CBoxTrigger **pTriggers, unsigned int TriggerCount);
    void ClearConstraintTriggers();
    void RecordDestinationMarkers(CAITeamHandle, BuddyTeam);
    void EnableSecure(bool);
    void EnableThirdAssetSecuring(bool);
    bool IsCurrentlyOverExitBox();
    void SetSecurable(CCore *);
    CCore *GetSecurable() const;
    bool IsIndoors();
    void SetInputX(float);
    void SetInputY(float);
    uint32_t GetHighestPriorityUseObject(const ZeroVector3 &pos, CAIActor *pActor);
    CRC GetUseObjectDescriptionKey(int id, CBaseObject **ppOutObject);
    CRC GetHighestPriorityUseObjectDescriptionKey(CBaseObject **ppOutObject);
    bool ChooseInitialPosition(ZeroVector3, bool);
    void DetermineCursorType();
    void HandleAxes(float x, float y, float dt);
    void HandleMouseAxes(float x, float y, float dt);
    void HandleStickAxes(float x, float y, float dt);
    void UpdateLogicalPosition();
    bool UpdateCameraInfo();
    void UpdateIcons(float dt);
    void SubmitExtraIndoorVisuals(ZeroCamera *pCam, bool bShowMesh);
    bool ProjectToScreen(ZeroVector3, ZeroVector3 &);
    bool DetermineDeadOrInjured();
    bool DetermineInteraction();
    void DetermineEnviron();
    void SubmitLiveMarker(ZeroCamera *pCam, CMovementCursor::CLiveMarker &marker, bool bDestMarkers);
    CMovementCursor::CLiveMarker *FindDestinationMarker(CAITeamHandle, BuddyTeam);
    CMovementCursor::CLiveMarker *CreateDestinationMarker(CAITeamHandle, BuddyTeam);
    ZeroVector3 CalcVel();
    void HandleFormOrient(float x, float y);
    void AttemptMoveTo(ZeroVector3);
    bool MoveTo(ZeroVector3, CMovementCursor::CLocationData &);
    void ApplyLimits(ZeroVector3 &Pos, float PosY);
    void PushCamera(float dt);
    bool IsAcceptable(const ZeroVector3 &Pos, float PosY);
    bool IsVisibleFromAnySoldier(const ZeroVector3 &Pos, float PosY);
    bool IsVisbleFrom(CAISoldier *pSoldier, const ZeroVector3 &TestPos);
    void GetUseObjectList(const ZeroVector3 &vPos, CAIActor *pActor,
            ZeroList<CMovementCursor::CUseObject *> &useList);
    bool IsWithinConstraints(const ZeroVector3 &pos) const;
    void BuildLiveMarkerCircle();
    void AddLiveMarkerCircle(ZeroVertexRecord &rec, ZeroVector3 &center, float radius, ZeroColor &color);
    int GetSnapPos(CAICellEdge *pEdge, ZeroVector3 *pDestVecs, int maxVecs);
    ZeroVector3 GetSoldierPos();
    CMovementCursor &operator=(const CMovementCursor &) = default;

    ZeroMatrix _CamMat;
    ZeroMatrix _ProjMat;
    ZeroCamera *_pRenderCam;
    ZeroVector3 _Front2D;
    ZeroVector3 _Right2D;
    float _CamZoom;
    CMovementCursor::CLocationData _PresentLocationData;
    bool _bFormOrientState;
    bool _bUseFormOrient;
    ZeroVector3 _FormOrient;
    ZeroVector3 _LastVisiblePos;
    CMovementCursor::TActiveState _State;
    CMovementCursor::TCursorMode _Mode;
    CUIAnimMesh _MeshIcon[20];
    unsigned char _IconAlpha;
    unsigned char _CursorAlpha;
    float _fFadeTime = 0.0f;  // not yet counted in _CursorAlpha: one step for each of the original's pictures
    unsigned char _TeamAlpha[2];
    CMovementCursor::CProceduralMesh _Procedural;
    CUIAnimMesh _Mesh;
    ZeroObject *_pMeshTargetYes;
    ZeroObject *_pMeshTargetNo;
    ZeroObject *_pMeshExitYes;
    ZeroObject *_pMeshExitNo;
    ZeroObject *_pMeshTempNoGo;
    ZeroObject *_pMeshPermNoGo;
    ZeroObject *_pMeshMove;
    CUIMeshTrails _Trails;
    CMovementCursor::CLiveMarker _DestinationMarkers[4];
    CMovementCursor::CLiveMarker _CurrentLiveMarker;
    unsigned int _DestinationMarkerSequence;
    ZeroVector3 _LiveMarkerCircle[13];
    CUIAnimMesh _LiveMark;
    CUIAnimMesh _TLLiveMark;
    TCursorType _CursorType;
    TCursorType _OldCursorType;
    bool _bBreachable;
    bool _bAtValidPos;
    ZeroVector3 _IconOffset;
    float _XInput;
    float _YInput;
    CRC _SelectedTeam;
    CUIFont *_pFont;
    CMovementCursor::TOffscreen _Offscreen;
    CAICellEdge *_pCurrEdge;
    bool _bTargetListValid;
    ZeroList<CCore *> _TargetList;
    CCore *_pDeadOrInjured;
    CAISoldier *_pInteract;
    CCASEVAC *_pCASEVAC;
    // What the level's scripts and objects have put there: one for the cursors of all players at this machine, and
    // the orders that arrive ask here too
    static inline bool _bLevelComplete;
    static inline CMovementCursor::CInteraction _Interactions[100];
    static inline int _InteractionCount;
    static inline CBoxTrigger *_ExitTriggers[100];
    static inline int _ExitCount;
    static inline CBoxTrigger *_TempNoGoTriggers[100];
    static inline CRC _crcTempNoGoCinematic[100];
    static inline bool _bTempNoGoCommonCinematic[100];
    static inline bool _bTempNoGoCharlieOnly[100];
    static inline int _TempNoGoCount;
    static inline CBoxTrigger *_PermNoGoTriggers[100];
    static inline CRC _crcPermNoGoCinematic[100];
    static inline bool _bPermNoGoCommonCinematic[100];
    static inline int _PermNoGoCount;
    static inline CBoxTrigger *_CinemaTriggers[100];
    static inline int _CinemaTriggersCID[100];
    static inline int _CinemaTriggerCount;
    static inline CBoxTrigger *_TargetTriggers[100];
    static inline int _TargetCount;
    static inline ZeroList<CMovementCursor::CCursorManualTrigger> _ActivateManualTriggers;
    static inline ZeroList<CMovementCursor::CUseObject> _UseObjects;
    static inline CBoxTrigger *_pConstraintTriggers[8];
    static inline unsigned int _ConstraintCount;
    static inline bool _bEnableSecure;
    static inline CCore *_pSecurableSoldier;
    static inline bool _bThirdAssetCanSecure;
    float _axisInputX;
    float _axisInputY;
    HUDCSDType _PrevCSDType;
    static CMovementCursor::CIconInfo s_IconInfo[20];
};

CMovementCursor &MovementCursor();

extern float g_HACK_MAX_TARGET_DIST;
extern ZeroPoint<int> g_HACKLastMousePos;
extern local_players::PerPlayer<bool> g_bOpenCursorAtSoldier;
extern local_players::PerPlayer<bool> g_bCursorWaitUntilDownReleased;

}  // namespace fswth
