#pragma once
#include "fswth/fwd.h"
#include "fswth/gameobject/GameObject.h"
#include "fswth/libraries/zero/ZeroList.h"

#include <vector>

namespace fswth {

class CLODObject : public CGameObject {
public:
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    CLODObject(CLoadData *pData);
    CLODObject(CLODObject &) = default;
    CLODObject(const ZeroObjectData &);
    CLODObject();
    virtual ~CLODObject();
    static void UpdateAll(bool bPreRender);
    bool Update();
    virtual void Render(uint32_t nFlags) override;
    static float GetFadeRange();
    bool IsSeenThrough() const { return _bFade && _lLODAlpha && _lLODAlpha != 0xff; }
    float GetFadeDistance() const;
    void SetFadeDistance(float);
    ZeroObject *GetLODObject() const;
    static void Cleanup();
    void Setup();
    void PostSetup();
    CLODObject &operator=(const CLODObject &) = default;

    unsigned short _bFade : 1;
    unsigned short _bInheritCulling : 1;
    unsigned short _bPostSetup : 1;
    unsigned short _bDetach : 1;
    unsigned short _lLODAlpha : 8;
    short _lLODDistance;
    ZeroObject *_pLODObject;
    static const ZeroRttiInfo rtti;
    static const float _fLODRange;
    static const float _fDefaultLODDistance;
    static std::vector<CLODObject *> _kLODObjects;  // the newest is updated first
};

}  // namespace fswth
