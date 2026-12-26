#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroArray.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"

namespace fswth {

struct WLDMultiPath {
    CRC name;
    int points;
    int links;
};

class CLocator {
public:
    CLocator(const CLocator &) = default;
    CLocator(const ZeroVector3 &pos, const ZeroVector3 &dir, CRC);
    const ZeroVector3 &GetPosition() const;
    const ZeroVector3 &GetDirection() const;
    CRC GetNameCRC() const;
    void Render(ZeroCamera *, ZeroColor *);
    uint32_t HashState() const;
    CLocator &operator=(const CLocator &) = default;

    const ZeroVector3 _position;
    const ZeroVector3 _direction;
    const CRC _crcName;
};

class CPath {
public:
    CPath(const CPath &) = default;
    CPath(CRC);
    CPath();
    virtual ~CPath();
    static bool ParseAndCreate();
    void Clear();
    int GetNbLocators() const;
    CLocator *GetLocator(int lIndex) const;
    CLocator *GetLocator(CRC) const;
    void AddLocator(CLocator *pLoc);
    CRC GetNameCRC() const;
    void SetPathFind(bool);
    bool ShouldPathFind() const;
    virtual void Render(ZeroCamera *pCam, ZeroColor *pColor);
    CPath &operator=(const CPath &) = default;

    ZeroList<CLocator *> _kLocatorList;
    const CRC _crcName;
    bool _bPathFind;
};

class CMultiPath : public CPath {
public:
    CMultiPath(CRC, int);
    static bool ParseAndCreate(WLDMultiPath *desc);
    int NextNode_GetNodeID(int lIndex, int id);
    int NextNode_GetNodeCount(int lIndex);
    void NextNode_AddNodeID(int lIndex, int id);
    void GenerateRegularPath(CPath *path, ZeroVector3 &currPos, int node_current, int node_next, int &ret_lastnode,
            int &ret_lastnode_previous);
    virtual void Render(ZeroCamera *pCam, ZeroColor *pColor) override;

    ZeroArray<ZeroList<int> > _NextNodeList;
};

class CAreaTriggerData : public CLoadSave {
public:
    virtual CLoadSave::TSaveLoadError IsReadyToSave() override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *, TLoadSavePass) override;
    CAreaTriggerData(const CAreaTriggerData &) = default;
    CAreaTriggerData(CRC, const ZeroMatrix &, const ZeroVector3 &);
    CRC GetNameCRC() const;
    const ZeroMatrix &GetMatrix() const;
    const ZeroVector3 &GetExtents() const;
    bool PointInside(const ZeroVector3 &point);
    bool CircleInside(const ZeroVector3 &pos, float radius);
    void Render(ZeroCamera *pCam);
    uint32_t HashState() const;
    CAreaTriggerData &operator=(const CAreaTriggerData &) = default;

    const CRC _crcName;
    const ZeroVector3 _Extents;
    const ZeroMatrix _Matrix;
};

}  // namespace fswth
