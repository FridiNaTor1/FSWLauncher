#pragma once
#include "fswth/fwd.h"
#include "fswth/gameobject/AnimObject.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"

namespace fswth {

class CAnimProp : public CAnimObject {
public:
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    CAnimProp(CAnimProp &) = default;
    CAnimProp();
    virtual void InitInstance(const WLDAnimProp *pDesc);
    static CAnimProp *CreateAnimProp(const WLDAnimProp *pDesc);
    bool IsActive() const;
    virtual bool Activate(bool bActivate);
    virtual bool Update(float dt);
    // The first half of Update: the time, and which pose belongs to it. False: there is none
    bool Advance(float dt);
    // That pose in _Rot and _Pos
    void SamplePose();
    // It moves for the eye alone: nobody in the game asks where its parts are
    bool IsForTheEye() const { return _bAmbient && !_bAsked && !_bHasHavok && !_pDynamicCell; }
    // In the game only its bodies matter: a step puts them, and what the scene finds it by, where they belong. The other parts
    // follow when a picture shows it
    bool IsPosedLate() const { return !_bAsked && !_bShownInParts && !_pDynamicCell && !(_Flags & FLAG_REFLECT); }
    virtual void ShowPose() override;
    // Somebody has looked it up by its name, so he may ask where any of its parts is
    void Ask();
    ZeroObject *GetSceneRoot() const;
    bool IsAmbient() const;
    void SetAmbient(bool);
    bool StartAnimation(CRC, bool, float, float);
    float GetAnimLength(const char *pszName);
    virtual void Render(uint32_t nFlags) override;
    float GetTime() const;
    CAnimation *GetCurAnim() const;
    virtual void SetHidden(bool isHidden) override;
    CAIDynamicCell *GetDynamicCell() const;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void AnimLoadSave(CBitStream *pStream, TLoadSavePass pass);
    virtual ~CAnimProp();
    void SetupHavok(const WLDAnimProp *pDesc);
    static bool HasHavok(ZeroObject *pObject);
    static void UpdateHavok(ZeroObject *pObject);
    ZeroObject *FindSceneRoot();
    bool FindParentMesh(ZeroObject *pObject) const;
    bool FindParentSibling(ZeroObject *pObject) const;
    CAnimProp &operator=(const CAnimProp &) = default;

    CAnimation *_pCurAnim;
    CAnimation *_pIdleAnim;
    CAnimation *_pLoopAnim;
    float _fTime;
    float _fSpeed;
    unsigned int _bActive : 1;
    unsigned int _bLoop : 1;
    unsigned int _bAmbient : 1;
    unsigned int _bHasHavok : 1;
    unsigned int _bAsked : 1;  // somebody has looked it up by its name
    unsigned int _bShownInParts : 1;  // the scene has parts of it as objects of their own (CLODObject::PostSetup)
    CAIDynamicCell *_pDynamicCell;
    ZeroColor _kMaterialColor;
    ZeroObject *_pSceneRoot;
    static const ZeroRttiInfo rtti;

private:
    void SampleBone(int nBone, const CAnimation &kAnim);
    bool FollowBodies(ZeroObject &kObject, bool bToRoot, bool bHidden);

    CAnimation *_pPose = nullptr;  // the pose that isn't in the parts yet; null: they are where they belong
    float _fPose = 0.0f;           // where in it, 0 to 1
};

}  // namespace fswth
