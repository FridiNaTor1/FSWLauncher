#pragma once
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CLoadSave {
public:
    enum TSaveLoadError : int {
        eFailure, eAlpha, eBravo, eEnemy, eMoving, eSuccess,
    };

    static void FlushDebug();
    static void SavePtr(CBitStream *stream, CLoadSave *ptr);
    static CLoadSave *LoadPtr(CBitStream *pStream);
    void SetSaveIDInternal(uint32_t id);
    static void CreateCache(uint32_t maxsize);
    static void FreeCache();
    CLoadSave(const CLoadSave &);
    CLoadSave();
    virtual ~CLoadSave();
    virtual CLoadSave::TSaveLoadError IsReadyToSave();
    virtual void LoadSave(CBitStream *, TLoadSavePass) = 0;
    static bool IsLoading();
    static CLoadSave *GetLS(uint32_t id);
    static CLoadSave *FindLS(uint32_t id);
    static uint32_t GetMaxID();
    static void SetMaxID(uint32_t);
    static void MarkAllOwned();
    // Not in the original, where every copy had the same objects: the level's own get their numbers anew when all are
    // there, `first` in this order, then the others in theirs, so that a save means the same thing with every copy. Those
    // only this copy has go into a list of their own, behind the numbers (OWN_IDS).
    static void NumberLevel(const std::vector<CLoadSave *> &first, const std::vector<CLoadSave *> &own);
    bool IsOnlyHere() const { return _ID != 0xffffffff && _ID >> 1 >= OWN_IDS; }
    static constexpr uint32_t OWN_IDS = 0x40000000;
    static void Enable(bool);
    static bool IsEnabled();
    uint32_t GetSaveID() const;
    void SetSaveID(uint32_t id);
    void UnregisterSaveID();
    bool IsOwned();
    void SetOwned(bool bOwned);
    virtual const char *GetDebugName() const = 0;
    virtual int GetLoadSaveTypeID() const;
    CLoadSave &operator=(const CLoadSave &) { return *this; }

    uint32_t _ID;
    CLoadSave *_Next;
    CLoadSave **_Prev;
    static uint32_t s_StaticIDs;
    static uint32_t _MaxID;
    static CLoadSave *s_List;
    static CLoadSave *s_OwnList;
    static CLoadSave **s_Last;
    static uint32_t _IDBitSize;
    static bool _bEnabled;
    static uint32_t s_CacheSize;
    static CLoadSave **s_Cache;
    static bool s_bLoading;
    static bool s_bNoCreating;
};

void LoadSave_VectorList(ZeroList<ZeroVector3> &kList, CBitStream *pStream, TLoadSavePass pass);
void LoadSave_IntList(ZeroList<int> &kList, CBitStream *pStream, TLoadSavePass pass);
void LoadSave_CoreList(ZeroList<CCore *> &kList, CBitStream *pStream, TLoadSavePass pass);
void LoadSave_EdgeList(ZeroList<CAICellEdge *> &kList, CBitStream *pStream, TLoadSavePass pass);

}  // namespace fswth
