#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCursorLocatorTrigger : public CTriggerExpression {
public:
    CCursorLocatorTrigger(const CCursorLocatorTrigger &) = default;
    CCursorLocatorTrigger(CLocator *pLocator, float fDistance, CAICellmap::TPosCode formation);
    CCursorLocatorTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CLocator *pLocator, float fDistance, CAICellmap::TPosCode formation);
    static CTrigger CreateTrigger(CRC, float);
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CCursorLocatorTrigger &operator=(const CCursorLocatorTrigger &) = default;

    CAICellmap::TPosCode _desiredFormation;
    CLocator *_pLocator;
    ZeroVector3 _vTLExpectedPos;
    ZeroVector3 _vARExpectedPos;
    ZeroVector3 _vRExpectedPos;
    ZeroVector3 _vGExpectedPos;
    float _fDistanceSq;
    float _fUpdateTime;
    bool _bLastReturned;
    CAISoldier *_pAlphaTLSoldier;
    CAISoldier *_pAlphaARSoldier;
    CAISoldier *_pAlphaGSoldier;
    CAISoldier *_pAlphaRSoldier;
    CAISoldier *_pBravoTLSoldier;
    CAISoldier *_pBravoARSoldier;
    CAISoldier *_pBravoGSoldier;
    CAISoldier *_pBravoRSoldier;
    static const CRC _crcTrigger;
};

}  // namespace fswth
