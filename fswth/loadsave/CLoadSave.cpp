#include "fswth/loadsave/CLoadSave.h"

#include <cstdio>

#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

uint32_t CLoadSave::_MaxID = 1;
CLoadSave **CLoadSave::s_Last = &CLoadSave::s_List;
uint32_t CLoadSave::_IDBitSize = 32;
bool CLoadSave::_bEnabled = true;
CLoadSave *CLoadSave::s_List;
CLoadSave *CLoadSave::s_OwnList;
uint32_t CLoadSave::s_CacheSize;
CLoadSave **CLoadSave::s_Cache;
bool CLoadSave::s_bLoading;
bool CLoadSave::s_bNoCreating;
uint32_t CLoadSave::s_StaticIDs;

CLoadSave::CLoadSave() : _ID(0xffffffff), _Next(nullptr), _Prev(nullptr) {
    if (!_bEnabled)
        return;
    _ID = 0;
    _Prev = s_Last;
    *s_Last = this;
    s_Last = &_Next;
    SetSaveID(_MaxID + 1);
}

// A copy is an object of its own. (The original's copies would share their list links.)
CLoadSave::CLoadSave(const CLoadSave &) : CLoadSave() {}

uint32_t CLoadSave::GetSaveID() const {
    return _ID >> 1;
}

void CLoadSave::SetSaveIDInternal(uint32_t id) {
    _ID = id * 2 | (_ID & 1);
}

void CLoadSave::SetSaveID(uint32_t id) {
    if (s_Cache) {
        const uint32_t old = _ID >> 1;
        if (old > 1 && old <= s_CacheSize + 1)
            s_Cache[old - 2] = nullptr;
        if (id > 1 && id <= s_CacheSize + 1)
            s_Cache[id - 2] = this;
    }
    if (_ID >> 1 == _MaxID)
        _MaxID--;
    _ID = (_ID & 1) | id * 2;
    if (_MaxID < id)
        _MaxID = id;
}

bool CLoadSave::IsOwned() {
    return _ID & 1;
}

void CLoadSave::SetOwned(bool bOwned) {
    _ID |= bOwned;
}

CLoadSave::~CLoadSave() {
    UnregisterSaveID();
}

void CLoadSave::UnregisterSaveID() {
    if (_ID == 0xffffffff)
        return;
    const uint32_t id = _ID >> 1;
    if (s_Cache && id > 1 && id <= s_CacheSize + 1)
        s_Cache[id - 2] = nullptr;
    if (s_Last == &_Next)
        s_Last = _Prev;
    *_Prev = _Next;
    if (_Next)
        _Next->_Prev = _Prev;
    if (_MaxID == id)
        _MaxID--;
    _ID = 0xffffffff;
}

CLoadSave *CLoadSave::GetLS(uint32_t id) {
    if (s_Cache && id > 1 && id <= s_CacheSize + 1)
        return s_Cache[id - 2];
    for (CLoadSave *p = s_List; p; p = p->_Next)
        if (p->_ID >> 1 == id)
            return p;
    return nullptr;
}

CLoadSave *CLoadSave::FindLS(uint32_t id) {
    return id ? GetLS(id) : nullptr;
}

void CLoadSave::MarkAllOwned() {
    for (CLoadSave *p = s_List; p; p = p->_Next)
        p->_ID |= 1;
    s_StaticIDs = _MaxID;
}

void CLoadSave::NumberLevel(const std::vector<CLoadSave *> &first, const std::vector<CLoadSave *> &own) {
    const auto unlink = [](CLoadSave *p) {
        if (s_Last == &p->_Next)
            s_Last = p->_Prev;
        *p->_Prev = p->_Next;
        if (p->_Next)
            p->_Next->_Prev = p->_Prev;
    };
    const auto link = [](CLoadSave **&last, CLoadSave *p) {
        p->_Next = nullptr;
        p->_Prev = last;
        *last = p;
        last = &p->_Next;
    };
    for (const auto *list : {&first, &own})
        for (CLoadSave *p : *list)
            unlink(p);
    CLoadSave *pOthers = s_List;
    s_List = nullptr;
    s_Last = &s_List;
    _MaxID = 1;
    const auto number = [&](CLoadSave *p) {
        link(s_Last, p);
        p->_ID = ++_MaxID * 2 | (p->_ID & 1);
    };
    for (CLoadSave *p : first)
        number(p);
    for (CLoadSave *p = pOthers, *next; p; p = next) {
        next = p->_Next;
        number(p);
    }
    s_OwnList = nullptr;
    CLoadSave **last = &s_OwnList;
    uint32_t id = OWN_IDS;
    for (CLoadSave *p : own) {
        link(last, p);
        p->_ID = id++ * 2 | 1;
    }
}

void CLoadSave::CreateCache(uint32_t maxsize) {
    s_CacheSize = maxsize;
    s_Cache = new CLoadSave *[maxsize]();
    for (CLoadSave *p = s_List; p; p = p->_Next)
        if (const uint32_t id = p->_ID >> 1; id > 1 && id <= maxsize + 1)  // the original does not check
            s_Cache[id - 2] = p;
}

void CLoadSave::FreeCache() {
    delete[] s_Cache;
    s_Cache = nullptr;
    s_CacheSize = 0;
}

void CLoadSave::SavePtr(CBitStream *stream, CLoadSave *ptr) {
    if (ptr && ptr->IsOnlyHere()) {  // nothing is known to point there
        std::fprintf(stderr, "a save would point at something only this copy has: %s\n", ptr->GetDebugName());
        ptr = nullptr;
    }
    stream->WriteBit(ptr != nullptr);
    if (ptr)
        stream->WriteBits(ptr->_ID >> 1, _IDBitSize);
}

CLoadSave *CLoadSave::LoadPtr(CBitStream *pStream) {
    return pStream->ReadBit() ? FindLS(pStream->ReadBits(_IDBitSize)) : nullptr;
}

namespace {
template <typename T, typename W, typename R>
void LoadSaveList(ZeroList<T> &kList, CBitStream *pStream, bool bSave, bool bLoad, W write, R read) {
    if (bSave) {
        pStream->WriteBits(static_cast<uint16_t>(kList.GetCount()), 16);
        for (auto *n = kList.GetFirst(); n; n = n->next)
            write(n->info);
    } else if (bLoad) {
        kList.RemoveAll();
        for (uint32_t i = pStream->ReadBits(16); i; i--)
            read();
    }
}
}  // namespace

void LoadSave_VectorList(ZeroList<ZeroVector3> &kList, CBitStream *pStream, TLoadSavePass pass) {
    LoadSaveList(kList, pStream, pass == LSP_SAVE, pass == LSP_LOAD, [&](const ZeroVector3 &v) { pStream->WriteVector3(v); },
            [&] { kList.Append(pStream->ReadVector3()); });
}

void LoadSave_IntList(ZeroList<int> &kList, CBitStream *pStream, TLoadSavePass pass) {
    LoadSaveList(kList, pStream, pass == LSP_SAVE, pass == LSP_LOAD, [&](int i) { pStream->WriteBits(i, 32); },
            [&] { kList.Append(static_cast<int>(pStream->ReadBits(32))); });
}

void LoadSave_CoreList(ZeroList<CCore *> &kList, CBitStream *pStream, TLoadSavePass pass) {
    LoadSaveList(kList, pStream, pass == LSP_LINK_SAVE, pass == LSP_LINK_LOAD,
            [&](CCore *p) { CLoadSave::SavePtr(pStream, p); },
            [&] { kList.Append(static_cast<CCore *>(CLoadSave::LoadPtr(pStream))); });
}

// By name; edges the map does not have are left out
void LoadSave_EdgeList(ZeroList<CAICellEdge *> &kList, CBitStream *pStream, TLoadSavePass pass) {
    LoadSaveList(kList, pStream, pass == LSP_SAVE, pass == LSP_LOAD, [&](CAICellEdge *p) { pStream->WriteCRC(p->_Name); },
            [&] {
                if (CAICellEdge *p = CAICellmap::Get().FindEdgeByName(pStream->ReadCRC()))
                    kList.Append(p);
            });
}

void CLoadSave::FlushDebug() {}

CLoadSave::TSaveLoadError CLoadSave::IsReadyToSave() {
    return eSuccess;
}

bool CLoadSave::IsLoading() {
    return s_bLoading;  // inlined
}

uint32_t CLoadSave::GetMaxID() {
    return _MaxID;  // inlined
}

void CLoadSave::SetMaxID(uint32_t value) {
    _MaxID = value;  // inlined
}

void CLoadSave::Enable(bool bEnable) {
    _bEnabled = bEnable;  // inlined
}

bool CLoadSave::IsEnabled() {
    return _bEnabled;  // inlined
}

int CLoadSave::GetLoadSaveTypeID() const {
    return -1;
}

}  // namespace fswth
