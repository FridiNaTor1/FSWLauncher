#pragma once
#include "fswth/fwd.h"
#include "fswth/cinematics/CCinematic.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CEventCinematic : public CCinematic {
public:
    virtual void Play();
    virtual void Kill() override;
};

class CEventAnimSet : public CEventCinematic {
public:
    virtual void Kill() override;
    CEventAnimSet(const CEventAnimSet &) = default;
    CEventAnimSet();
    virtual ~CEventAnimSet();
    void AddRef();
    void Release();
    virtual bool UsesCamera() override;
    void Setup(CRC);
    virtual void Play() override;
    virtual void Update(float dt) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    static CEventAnimSetPtr Create(CRC);
    static void Save(CBitStream *pStream, const CEventAnimSetPtr &EventAnimSet);
    static void Load(CBitStream *pStream, CEventAnimSetPtr &EventAnimSet);
    CEventAnimSet &operator=(const CEventAnimSet &) = default;

    int _RefCount;
    static ZeroList<CEventAnimSet *> _EventAnimSetList;
};

}  // namespace fswth
