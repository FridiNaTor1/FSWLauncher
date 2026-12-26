#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/physics/Constraints.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

enum HK_LAYER : int {
    HK_LAYER_NONE, HK_LAYER_STATIC, HK_LAYER_DYNAMIC, HK_LAYER_DYNAMIC_SPECIAL, HK_LAYER_WATER_BODY,
    HK_LAYER_WATER_PHANTOM, HK_LAYER_CHARACTER, HK_LAYER_VEHICLE, HK_LAYER_RAGDOLL, HK_LAYER_PROJECTILE,
    HK_LAYER_DEBRIS, HK_LAYER_RAYCAST_DEFAULT, HK_LAYER_RAYCAST_STATICONLY, HK_LAYER_RAYCAST_CHARACTERONLY,
    HK_LAYER_RAYCAST_BULLET, HK_LAYER_RAYCAST_CAMERA, HK_LAYER_GHOSTS, HK_LAYER_CAMERA, HK_LAYER_EXPLOSION,
    HK_LAYER_DEATHCAMERA, HK_LAYER_COUNT,
};

struct CRCPair {
    CRCPair(const CRCPair &) = default;
    CRCPair(const CRC, const CRC);
    int operator==(const CRCPair &) const;
    int operator<(const CRCPair &) const;
    int operator>(const CRCPair &) const;
    CRCPair &operator=(const CRCPair &) = default;

    CRC _crc1;
    CRC _crc2;
};

class CHavokMeshDescriptor {
public:
    ZeroTree<ZeroHavokRBDescriptor *,CRC> _kBodies;
    ZeroTree<ZeroHavokPRDescriptor *,CRC> _kShapes;
    ZeroTree<ZeroHavokCSDescriptor *,CRCPair> _kConstraints;
};

class ZeroHavokCSDescriptor {
public:
    CRC _RB1TransformCRC;
    CRC _RB2TransformCRC;
    float _strength;
    float _tau;
    unsigned int _bIsBreakable;
    float _linBreakingStrength;
    float _angBreakingStrength;
    unsigned int _etype;
    float _twistMin;
    float _twistMax;
    float _coneMin;
    float _coneMax;
    float _planeMin;
    float _planeMax;
    bool _bIsLimited;
    float _range;
    float _maxLimitAngleA;
    float _maxLimitAngleB;
    float _limitFriction;
    ZeroVector3 _PositionA;
    ZeroVector3 _PositionB;
    ZeroVector3 _DirectionA;
    ZeroVector3 _DirectionB;
    ZeroVector3 _planeAxisA;
    ZeroVector3 _planeAxisB;
    uint32_t _MSHNameCRC;  // was in one place with the data
    hkConstraintData *_pConstraintData;
};

class ZeroHavokPRDescriptor {
public:
    CRC _nameCRC;
    unsigned int _flags;
    ZeroVector3 _position;
    float _dirMat[3][3];
    unsigned int _etype;
    ZeroVector3 _halfExtents;
    float _radius;
    int _nVertices;
    int _nPlanes;
    ZeroVector3 *_pVertices;
    ZeroVector4 *_pPlaneEquations;
    int _nPolygons;
    short *_pIndices;
    int _moppSize;
    uint32_t _lMOPP;  // was a pointer that held this offset in "havok_temp"
    uint32_t _MSHNameCRC;  // was in one place with the shape
    hkShape *_pShape;
};

class ZeroHavokRBDescriptor {
public:
    ZeroMatrix _worldMatrix;
    unsigned int _nPrims;
    CRC *_pPrmitiveCRC;
    float _mass;
    float _elasticity;
    float _friction;
    unsigned int _flags;
    CRC _transFormCRC;
    CRC _MSHNameCRC;
};

// By the order of their creation: the original sorts by address, which differs from run to run
int ZeroCompare(CHavokBody *const &a, CHavokBody *const &b);
int ZeroCompare(hkConstraintInstance *const &a, hkConstraintInstance *const &b);
int ZeroCompare(hkShape *const &a, hkShape *const &b);

class CHavokManager : public hkEntityActivationListener, public hkEntityListener {
public:
    virtual const char *GetDebugName() const;
    static CHavokManager &Get();
    void Reset();
    bool Setup();
    void Cleanup();
    void Update(float fDelta);
    int CreateFilterGroup();
    int GetCharacterGroup() const;
    CRagdollSkeleton *GetRagdollSkeleton() const;
    const CHavokMopp &GetStandardMOPP() const;
    bool IsStandardMOPP(const hkShape *pShape) const;
    bool IsGhostMOPP(const hkShape *pShape) const;
    bool IsCameraMOPP(const hkShape *pShape) const;
    void AttachBody(CHavokBody *pBody, bool bActive);
    void DetachBody(CHavokBody *pBody);
    void AttachConstraint(hkConstraintInstance *pConstraint);
    void DetachConstraint(hkConstraintInstance *pConstraint);
    void AttachAction(hkAction *pAction);
    void DetachAction(hkAction *pAction);
    void AttachPhantom(hkPhantom *pPhantom);
    void DetachPhantom(hkPhantom *pPhantom);
    float GetGravity() const;
    void SetGravity(float fGravity);
    void CreateGhostWall(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, const CRC);
    CHavokBody *FindGhostWall(const CRC);
    void RemoveGhostWall(const CRC);
    void AddDelayedActivation(CHavokBody *pBody);
    void AddDelayedImpulse(CHavokBody *pBody, const ZeroVector3 &kWorldPos, const ZeroVector3 &kWorldForce,
            int nFrames);
    bool IsPointInsideWorld(const ZeroVector3 &kPosition) const;
    unsigned short GetUID();
    void InitLoaded();
    void InitInstance(CHavokMeshDescriptor *pDesc, ZeroObject *pObject, int &lFilterGroup);
    void InitInstance(ZeroObject *pObject, const CRC, const int);
    void InitPropInstance(CProp *pProp, const CRC);
    void AddBodyDescriptor(ZeroHavokRBDescriptor *pRBDesc);
    void AddShapeDescriptor(ZeroHavokPRDescriptor *pPRDesc);
    void AddConstraintDescriptor(ZeroHavokCSDescriptor *pCSDesc);
    CHavokMeshDescriptor *FindMeshDescriptor(const CRC) const;
    ZeroHavokPRDescriptor *FindShapeDescriptor(const CRC, const CRC) const;
    int GetDescriptorUsageCount(CHavokMeshDescriptor *pDesc, ZeroObject *pObject) const;
    CHavokBody *CreateRigidBody(ZeroHavokRBDescriptor *pRBDesc, int lFilterGroup);
    hkShape *CreateShape(ZeroHavokPRDescriptor *pPRDesc);
    hkConstraintInstance *CreateConstraint(ZeroHavokCSDescriptor *pCSDesc, CHavokBody *pBodyA, CHavokBody *pBodyB,
            bool bInstance);
    void ReleaseRigidBody(CHavokBody *pBody);
    void ReleaseShape(hkShape *pShape);
    void ReleaseConstraint(hkConstraintInstance *pConstraint);
    void RegisterModifiedBody(CHavokBody *pBody);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass ePass);
    CHavokManager(const CHavokManager &) = default;
    CHavokManager();
    virtual ~CHavokManager();
    void SetupWorld();
    void SetupMopps();
    hkWorld *GetHKWorld() const;
    CHavokMeshDescriptor *GetMeshDescriptor(const CRC);
    void UpdateWorld(float fDelta);
    void UpdateDelayedJobs(float fDelta);
    void UpdateGoawayEntities(float fDelta);
    void UpdateActiveEntities();
    void UpdateActiveReferenceMatrix(ZeroObject *pObject, const CHavokBody *pBody);
    CHavokBody *FindBodyByID(const unsigned short lID) const;
    static void FindDependantParentObjects(ZeroObject *pObject, ZeroList<ZeroObject *> &kObjects);
    // True: neither the object nor anything below it has a body, and it is marked so (ZeroObject::FLAG_BODILESS)
    static bool FindDependantChildEntities(ZeroObject *pObject, ZeroList<CHavokBody *> &kBodies);
    virtual void entityDeactivatedCallback(hkEntity *pEntity);
    virtual void entityActivatedCallback(hkEntity *pEntity);
    CHavokBody *CreateKeyFramedCharacterBox(ZeroVector3, ZeroVector3, float, bool);
    uint32_t HashState(bool fast) const;
    void ApplyCharacterKeyframe(CHavokBody *rb, const hkVector4 &newPosition, const hkQuaternion &newRotation,
            float invDeltaTime, float velocityGain, float linearCap, float angularCap);
    CHavokManager &operator=(const CHavokManager &) = default;

    bool _bTrackModifiedBodies;
    const ZeroVector3 _kWorldMin;
    const ZeroVector3 _kWorldMax;
    hkVariableTimestepper _kHKTimerStepper;
    hkWorld *_pHKWorld;
    hkGroupFilter *_pHKGroupFilter;
    CHavokMopp *_pStandardMOPP;
    CHavokMopp *_pGhostMOPP;
    CHavokMopp *_pCameraMOPP;
    CRagdollSkeleton *_pRagdollSkeleton;
    CHavokBreakableListener *_pBreakableListener;
    CHavokCollisionListener *_pCollisionListener;
    ZeroTree<CHavokBody *,CHavokBody *> _kAllBodies;
    ZeroTree<hkConstraintInstance *,hkConstraintInstance *> _kAllConstraints;
    ZeroTree<hkShape *,hkShape *> _kAllShapes;
    ZeroList<CHavokBody *> _kModifiedBodies;
    ZeroTree<CHavokBody *,CHavokBody *> _kActivatedBodies;
    ZeroList<CHavokBody *> _kGoawayBodies;
    ZeroList<CHavokBody *> _kGhostWalls;
    unsigned short _lNextRigidBodyID;
    unsigned short _lNextSystemGroup;
    unsigned short _lGhostWallGroup;
    unsigned short _lCharacterGroup;
    ZeroTree<CHavokMeshDescriptor *,CRC> _kMeshDescriptors;
    ZeroList<CHavokDelayedJob *> _kDelayedJobs;
};

class CHavokCollisionListener : public hkCollisionListener {
public:
    static void Enable(bool);
    static void Update(float fDelta);
    static void Cleanup();
    virtual void contactPointAddedCallback(hkContactPointAddedEvent &kEvent);
    virtual void contactPointRemovedCallback(hkContactPointRemovedEvent &kEvent);
    virtual void contactPointConfirmedCallback(hkContactPointConfirmedEvent &kEvent);

    static bool _bEnabled;
    static ZeroList<hkEntity *> _kEffectEntities;
};

class CHavokBreakableListener : public hkBreakableListener {
public:
    virtual void constraintBrokenCallback(hkBreakableConstraintEvent &kEvent);
};

class CHavokBroadPhaseBorder : public hkBroadPhaseBorder {
public:
    CHavokBroadPhaseBorder(const CHavokBroadPhaseBorder &) = default;
    CHavokBroadPhaseBorder(hkWorld *);
    void EnableWarning(bool);
    virtual void maxPositionExceededCallback(hkEntity *pEntity);
    CHavokBroadPhaseBorder &operator=(const CHavokBroadPhaseBorder &) = default;

    bool _bWarningEnabled;
};

}  // namespace fswth
