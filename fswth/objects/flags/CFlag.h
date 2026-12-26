#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CPointMassLink {
public:
    CPointMassLink(CPointMass *pOther, float k, float d);

    CPointMass *_pOther;
    float _K;
    float _d;
    float _curD;
};

class CPointMass {
public:
    void Setup(ZeroVector3 pos, float mass, float vdamp, bool bCollision, bool bFlat, bool bEdgeCollision);
    void SetAnchor(ZeroVector3 *);
    void SetInstance(CPointMass *pI);
    void Connect(CPointMass *pOtherMass, float k);
    ZeroList<CPointMassLink> &GetLinks();
    ZeroVector3 GetPos();
    ZeroVector3 &GetVirtualPos();
    ZeroVector3 *GetVirtualPosPtr();
    ZeroVector3 GetInstancePos(unsigned int age);
    ZeroVector3 GetNormal();
    float GetSpringSum();
    void ShiftUp(float fHeight);
    void Update_Forces(ZeroVector3 externalAcceleration);
    void Update_Position(float dt, bool bCollision, ZeroVector3 &origin);
    void Update_Normal(float fNormalScale);

    ZeroVector3 _Pos;
    ZeroVector3 _Normal;
    ZeroVector3 _VirtualPos;
    ZeroVector3 *_pAnchorPoint;
    ZeroVector3 _V;
    float _InverseMass;
    float _Vdamp;
    float _SpringSum;
    ZeroVector3 _NetForce;
    unsigned int _Age;
    int _RefCount;
    CPointMass *_pMaster;
    ZeroVector3 _History[30];
    ZeroList<CPointMassLink> _Links;
    unsigned int _bCollision : 1;
    unsigned int _bFlat : 1;
    unsigned int _bEdgeCollision : 1;
    // Not in the original: before the last step, for the pictures between two steps
    ZeroVector3 _LastPos;
    ZeroVector3 _LastNormal;
};

class CFlag : public ZeroObject {
public:
    enum TType : int {
        FLAG, BANNER, STREAMER, DRAPE, PENNANT, TARP, COUNT,
    };

    CFlag(const CFlag &) = delete;
    CFlag(const CRC &kName, CFlag::TType type, int xCount, int yCount, float xSpacing, float ySpacing,
            ZeroList<ZeroVector3 *> *pAnchors, bool bCollision, ZeroVector3 origin, ZeroVector3 forward,
            CRC texture, CFlag *pMaster);
    virtual ~CFlag();
    void ResolveInstance();
    virtual void Render(uint32_t nFlags) override;
    virtual void RenderSetup(ZeroRenderItem &item) override;
    void Update(float dt);
    void AddMasterRef();
    void AddAcceleration(const ZeroVector3 &);
    void ResetAcceleration();
    void SetAcceleration(const ZeroVector3 &);
    CFlag::TType GetType();
    bool NeedVerticalWind();
    ZeroVector3 &GetOrigin();
    void RequestUpdate();
    CPointMass *GetMass(int, int);
    ZeroVector3 *FindAnchor(ZeroList<ZeroVector3 *> &anchors, ZeroVector3 &pos);
    bool NeedAnchor(CFlag::TType type, int x, int y, int width, int height);
    void UpdateBounds();
    ZeroVector3 ComputeWind(float dt);
    void SampleEnvironmentLighting();
    CFlag &operator=(const CFlag &) = delete;

    ZeroVector3 _Origin;
    ZeroVector3 _BoundsOrigin;
    CPointMass *_pMasses;
    ZeroVector3 _Acceleration;
    ZeroList<ZeroVector3> _Anchors;
    ZeroVector3 *_pExtents[4];
    int _Width;
    int _Height;
    CFlag::TType _Type;
    ZeroMaterial *_pMaterial;
    CFlag *_pMaster;
    int _RefCount;
    ZeroColor _VertexColour;
    float _NormalMult;
    unsigned int _bCollision : 1;
    unsigned int _bVerticalWind : 1;
    unsigned int _bForceUpdate : 1;
    unsigned int _bLightingDirty : 1;
    unsigned int _bResolveInstance : 1;
    ZeroRenderDescriptor *_pDesc;  // one for each picture in the original
};

}  // namespace fswth
