#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIMemoryPool.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/path/CAILocalNodeGraph.h"
#include "fswth/ai/path/CAIPathGraph.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroTree.h"

namespace fswth {

class CAIResourceManager {
public:
    enum TResource : int {
        THREATTRACKING, GETTOTALCOVERAGE, SELFPRESERVATION, UNDERFIRE, FIRESECTOROCCUPATION, RESOURCE_COUNT,
    };
    class FrameSemaphore;
    class ActionHandleTableItem;
    class FrameSemaphore {
    public:
        void LoadSave(CBitStream *pStream, TLoadSavePass pass);

        ZeroList<uint32_t> _UserList;
        ZeroList<uint32_t>::Iterator _CurrentUser;
    };
    class ActionHandleTableItem {
    public:
        ActionHandleTableItem();
        void Invalidate();
        void LoadSave(CBitStream *pStream, TLoadSavePass pass);

        CAIAction *_pAction;
        unsigned int _ID;
    };
    typedef ZeroList<uint32_t> CAIUserIDList;

    CAIResourceManager(const CAIResourceManager &) = default;
    CAIResourceManager();
    static CAIResourceManager &Get();
    void Setup();
    void Cleanup();
    void Update(float dt);
    void Sync();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void Decommit();
    bool RequestResource(uint32_t ID, CAIResourceManager::TResource Resource);
    uint32_t RegisterForResource(CAIResourceManager::TResource Resource);
    CAIActionHandle BuildHandleForAction(CAIAction *pAction);
    CAIAction *GetActionPtrFromHandle(CAIActionHandle &handle);
    CAIMemoryPool<CAIGraphNodeLink<unsigned short> > *GetPool(CAIGraphNodeLink<unsigned short> *);
    CAIMemoryPool<CAIGraphNode<unsigned short> > *GetPool(CAIGraphNode<unsigned short> *);
    CAIMemoryPool<CAILocalNode> *GetPool(CAILocalNode *);
    int AddActionFactory(CAIAction *(*)(), const CRC &);
    CAIAction *NewActionByType(const CRC &kTypeName);
    CAIResourceManager &operator=(const CAIResourceManager &) = default;
    // The first argument of these only names the pool (AIPOOL_...); an index of 0xffff is "none"
    template <typename T, typename... Args>
    unsigned short AllocObject(T *pType, Args... args) {
        const unsigned short index = GetPool(pType)->AllocBlock();
        if (T *p = GetPool(pType)->GetBlock(index))
            *p = T(args...);
        return index;
    }
    template <typename T>
    T *GetBlock(T *pType, unsigned short index) {
        return GetPool(pType)->GetBlock(index);
    }
    template <typename T>
    void DeleteObject(T *pType, unsigned short index) {
        GetPool(pType)->DeleteBlock(index);
    }
    void DeleteObject(CAIGraphNode<unsigned short> *pType, unsigned short index);
    template <typename T>
    void DeleteAll(T *pType, ZeroList<unsigned short> &list) {
        for (auto it = list.GetHead(); it; ++it)
            DeleteObject(pType, *it);
        list.RemoveAll();
    }
    // The first four entries are for actions that are only asked, never carried out
    template <typename T, typename S>
    CAIActionHandle AllocAction(T *, S *pSetup);

    CAIResourceManager::FrameSemaphore _Semaphores[5];
    uint32_t _NextSerialID;
    CAIMemoryPool<CAILocalNode> _LocalNodePool;
    CAIMemoryPool<CAIGraphNode<unsigned short> > _GraphNodePool;
    CAIMemoryPool<CAIGraphNodeLink<unsigned short> > _GraphLinkPool;
    ZeroTree<CAIAction * (*)(void),int> _ActionFactories;
    unsigned int _NextActionSerialID;
    CAIResourceManager::ActionHandleTableItem _AllocatedActions[128];
};

template <typename T, typename S>
CAIActionHandle CAIResourceManager::AllocAction(T *, S *pSetup) {
    CAIActionHandle handle;
    int i = pSetup->_bVirtual ? 0 : 4;
    while (i < 128 && _AllocatedActions[i]._pAction)
        i++;
    if (i == 128)
        return handle;
    T *pAction = new T;
    const unsigned int id = pSetup->_bVirtual ? 1 : _NextActionSerialID;
    _AllocatedActions[i]._pAction = pAction;
    _AllocatedActions[i]._ID = id;
    if (!pSetup->_bVirtual)
        _NextActionSerialID++;
    pSetup->_ID = id;
    if (!pAction->Init(pSetup))
        return handle;
    handle._ResourceIndex = i;
    handle._ID = id;
    return handle;
}

extern bool g_AIResourceTime;
extern CAILocalNode *AIPOOL_LOCALNODE;
extern CAIGraphNode<unsigned short> *AIPOOL_GRAPHNODE;
extern CAIGraphNodeLink<unsigned short> *AIPOOL_GRAPHLINK;
extern bool g_AIResourceDisplay;
extern bool g_AIActionDisplay;

}  // namespace fswth
