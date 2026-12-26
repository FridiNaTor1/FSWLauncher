#include "fswth/ai/CAIResourceManager.h"

#include "engine/once.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIMemoryPool.h"
#include "fswth/ai/path/CAIPathGraph.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CScoreManager.h"

namespace fswth {

bool g_AIResourceTime = true;
CAILocalNode *AIPOOL_LOCALNODE;
CAIGraphNode<unsigned short> *AIPOOL_GRAPHNODE;
CAIGraphNodeLink<unsigned short> *AIPOOL_GRAPHLINK;
bool g_AIResourceDisplay;
bool g_AIActionDisplay;

void CAIResourceManager::Setup() {
    _NextSerialID = 1;
    _NextActionSerialID = 2;
    for (ActionHandleTableItem &item : _AllocatedActions)
        item.Invalidate();
    for (FrameSemaphore &semaphore : _Semaphores) {
        semaphore._UserList.RemoveAll();
        semaphore._CurrentUser = {};
    }
    static const struct {
        const char *level;
        int localNodes, graphNodes, links;
    } sizes[] = {
        {"campaigns.AC_MP", 6000, 6000, 0xffff}, {"levels.ot", 6000, 6000, 0xffff},
        {"levels.BD_End", 6000, 5500, 58000},    {"levels.ac", 4300, 3600, 50000},
        {"levels.mo_end", 5000, 5000, 55000},    {"levels.PR", 3000, 3000, 30000},
        {"levels.bd_start", 4500, 4000, 45000},
    };
    int localNodes = 0x2000, graphNodes = 0x2000, links = 0xffff;
    for (const auto &size : sizes) {
        if (CSettings::_pSettings && CSettings::_pSettings->_currentLevel == CRC(size.level)) {
            localNodes = size.localNodes;
            graphNodes = size.graphNodes;
            links = size.links;
            break;
        }
    }
    _LocalNodePool.Setup(localNodes, true, 0x330);
    _GraphNodePool.Setup(graphNodes, true, 0x1c4);
    _GraphLinkPool.Setup(links, true, 0x554);
}

CAIResourceManager &CAIResourceManager::Get() {
    return fsw::Once([]() -> auto & {
        static CAIResourceManager s_ResourceManager;
        return s_ResourceManager;
    });
}

void CAIResourceManager::Cleanup() {
    for (ActionHandleTableItem &item : _AllocatedActions) {
        delete item._pAction;
        item.Invalidate();
    }
    _LocalNodePool.Cleanup();
    _GraphNodePool.Cleanup();
    _GraphLinkPool.Cleanup();
    for (FrameSemaphore &semaphore : _Semaphores)
        semaphore._UserList.RemoveAll();
}

CAIActionHandle CAIResourceManager::BuildHandleForAction(CAIAction *pAction) {
    CAIActionHandle handle;
    for (int i = 0; pAction && i < 128; i++) {
        if (_AllocatedActions[i]._pAction == pAction) {
            handle._ResourceIndex = i;
            handle._ID = pAction->_ID;
            break;
        }
    }
    return handle;
}

// The original asks the actors of the running actions for their soldier (CAIActor::GetSoldierPtr) and drops the answer.
void CAIResourceManager::Sync() {
}

void CAIResourceManager::Decommit() {
    _LocalNodePool.Decommit();
    _GraphNodePool.Decommit();
    _GraphLinkPool.Decommit();
}

void CAIResourceManager::Update(float dt) {
    for (FrameSemaphore &semaphore : _Semaphores) {
        if (semaphore._UserList.GetCount() == 0)
            continue;
        if (semaphore._CurrentUser)
            ++semaphore._CurrentUser;
        else
            semaphore._CurrentUser = semaphore._UserList.GetHead();
    }
    for (ActionHandleTableItem &item : _AllocatedActions) {
        if (item._pAction && item._pAction->_RefCount == 0) {
            delete item._pAction;
            item.Invalidate();
        }
    }
}

uint32_t CAIResourceManager::RegisterForResource(CAIResourceManager::TResource Resource) {
    const uint32_t newID = _NextSerialID++;
    _Semaphores[Resource]._UserList.Prepend(newID);
    return newID;
}

bool CAIResourceManager::RequestResource(uint32_t ID, CAIResourceManager::TResource Resource) {
    if (!g_AIResourceTime)
        return true;
    auto &user = _Semaphores[Resource]._CurrentUser;
    return user && *user == ID;
}

void CAIResourceManager::FrameSemaphore::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        uint32_t i = 0;
        bool bFound = false;
        pStream->WriteBits(_UserList.GetCount(), 32);
        for (auto it = _UserList.GetHead(); it; ++it) {
            if (bFound || (_CurrentUser && *it == *_CurrentUser))
                bFound = true;
            else
                i++;
            pStream->WriteBits(*it, 32);
        }
        pStream->WriteBits(bFound ? i : 0xffffffffu, 32);
    } else if (pass == LSP_LOAD) {
        _UserList.RemoveAll();
        for (int n = static_cast<int>(pStream->ReadBits(32)); n > 0; n--)
            _UserList.Append(pStream->ReadBits(32));
        const uint32_t i = pStream->ReadBits(32);
        _CurrentUser = {};
        if (i != 0xffffffffu) {
            _CurrentUser = _UserList.GetHead();
            for (uint32_t n = 0; n < i && _CurrentUser; n++)
                ++_CurrentUser;
        }
    }
}

void CAIResourceManager::ActionHandleTableItem::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_TYPE_SAVE) {
        pStream->WriteBits(_pAction ? _pAction->GetTypeName().GetCRC() : 0, 32);
        pStream->WriteBits(_ID, 32);
    } else if (pass == LSP_TYPE_LOAD) {
        delete _pAction;
        const CRC kTypeName(static_cast<int>(pStream->ReadBits(32)));
        _pAction = kTypeName.GetCRC() ? CAIResourceManager::Get().NewActionByType(kTypeName) : nullptr;
        _ID = pStream->ReadBits(32);
    }
    if (_pAction)
        _pAction->LoadSave(pStream, pass);
}

void CAIResourceManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    for (FrameSemaphore &semaphore : _Semaphores)
        semaphore.LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteBits(_NextSerialID, 32);
        pStream->WriteBits(_NextActionSerialID, 32);
    } else if (pass == LSP_LOAD) {
        _NextSerialID = pStream->ReadBits(32);
        _NextActionSerialID = pStream->ReadBits(32);
    }
    for (ActionHandleTableItem &item : _AllocatedActions)
        item.LoadSave(pStream, pass);
}

void CAIResourceManager::DeleteObject(CAIGraphNode<unsigned short> *pType, unsigned short index) {
    if (CAIGraphNode<unsigned short> *node = _GraphNodePool.GetBlock(index))
        node->BreakNeighbourLinks();
    GetPool(pType)->DeleteBlock(index);
}

CAIAction *CAIResourceManager::NewActionByType(const CRC &kTypeName) {
    const auto *node = _ActionFactories.Find(static_cast<int>(kTypeName.GetCRC()));
    return node ? node->info() : nullptr;
}

CAIMemoryPool<CAIGraphNodeLink<unsigned short> > *CAIResourceManager::GetPool(CAIGraphNodeLink<unsigned short> *) {
    return &_GraphLinkPool;  // inlined
}

CAIMemoryPool<CAIGraphNode<unsigned short> > *CAIResourceManager::GetPool(CAIGraphNode<unsigned short> *) {
    return &_GraphNodePool;  // inlined
}

CAIMemoryPool<CAILocalNode> *CAIResourceManager::GetPool(CAILocalNode *) {
    return &_LocalNodePool;  // inlined
}

int CAIResourceManager::AddActionFactory(CAIAction *(*factory)(), const CRC &kTypeName) {
    _ActionFactories.Insert(factory, static_cast<int>(kTypeName.GetCRC()));  // inlined
    return _ActionFactories.count;
}

CAIResourceManager::ActionHandleTableItem::ActionHandleTableItem() {
    Invalidate();
}

void CAIResourceManager::ActionHandleTableItem::Invalidate() {
    _pAction = nullptr;
    _ID = 0;
}

CAIResourceManager::CAIResourceManager() {

}

CAIAction *CAIResourceManager::GetActionPtrFromHandle(CAIActionHandle &handle) {
    if (handle._ResourceIndex == -1 || handle._ID == 0)
        return nullptr;
    const ActionHandleTableItem &item = _AllocatedActions[handle._ResourceIndex];
    if (!item._pAction || item._ID != handle._ID || item._pAction->_ID != handle._ID)
        return nullptr;
    return item._pAction;
}

}  // namespace fswth
