#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CDeadGuy : public ZeroObject {
public:
    CDeadGuy(const CDeadGuy &) = default;
    CDeadGuy(CHuman *pSoldier);
    virtual ~CDeadGuy();
    bool Update(float fElapsedTime);
    const ZeroVector3 &GetPosition();
    static void UpdateAll(float fElapsedTime);
    static void AddDeadGuy(CHuman *pHuman);
    static void DeleteDeadGuy(CDeadGuy *pDeadGuy);
    static void ClearData();
    static bool FindPos(CRC, ZeroVector3 &);
    static const ZeroList<CDeadGuy *> &GetList();
    bool IsNearFlagObject();
    CDeadGuy &operator=(const CDeadGuy &) = default;

    CRC _cName;
    ZeroVector3 _vPosition;
    ZeroObject *_pSoldierData;
    float _fRemainingLife;
    static ZeroList<CDeadGuy *> _deadGuyList;
};

}  // namespace fswth
