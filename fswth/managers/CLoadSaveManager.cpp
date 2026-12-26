#include "fswth/managers/CLoadSaveManager.h"

#include <algorithm>
#include <cstdlib>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/vo/CAIVOReportmanager.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/hud/hud_misc/CHUDActorDataManager.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/hud/hud_misc/HUDManager.h"
#include "fswth/gameobject/GameObject.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/PakScene.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/objects/special_assets/CAirstrikeChopper.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CSavePointManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/CDisableUI.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

// The original's begins with "SOBS" and has no version; ours were like that, too, while a save was good for one copy only.
static constexpr uint32_t SAVE_ORIGINAL = 0x53424f53, SAVE_BEGIN = 0x56424f53, SAVE_END = 0x45424f53;  // "SOBS", "SOBV", "SOBE"
CLoadSaveManager::TReadable CLoadSaveManager::s_Last = READABLE;

// What the numbers of a save count on, and whose the part behind them is
static uint32_t g_CommonNumber, g_OwnNumber;

// (what the parents of a prop are called is each copy's own matter)
static uint32_t NumberOf(const std::vector<CLoadSave *> &objects, uint32_t number, bool bNames) {
    for (CLoadSave *p : objects) {
        const auto *pObject = static_cast<CGameObject *>(p);
        const CRC name = bNames ? pObject->id : pObject->GetTypeID();
        number = CalcCRC(&name.crc, sizeof name.crc, number);
    }
    return number;
}

void CLoadSaveManager::Cleanup() {
    CLoadSave::s_List = CLoadSave::s_OwnList = nullptr;
    CLoadSave::s_Last = &CLoadSave::s_List;
    CLoadSave::_MaxID = 1;
    _bHasSaved = false;
}

// The managers, in the order of the stream
bool CLoadSaveManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CPlayerManager::Get().LoadSave(pStream, pass);
    CScoreManager::Get().LoadSave(pStream, pass);
    CReplayManager::Get().LoadSave(pStream, pass);
    CScriptManager::Get().LoadSave(pStream, pass);
    CAIManager &ai = CAIManager::Get();
    ai._teamHandleManager.LoadSave(pStream, pass);
    CAIResourceManager::Get().LoadSave(pStream, pass);
    if (pass == LSP_LINK_LOAD)
        ai._MiscActors.RemoveAll();
    LoadSave_PtrList(ai._MiscActors, pStream, pass);
    CAICellmap::Get().LoadSave(pStream, pass);
    CSpawnManager::Get().LoadSave(pStream, pass);
    CGroupManager::Get().LoadSave(pStream, pass);
    CSavePointManager::Get().LoadSave(pStream, pass);
    CCASEVACManager::Get().LoadSave(pStream, pass);
    CObjectiveManager::Get().LoadSave(pStream, pass);
    HUDManager::LoadSave(pStream, pass);
    CHUDActorDataManager::Get().LoadSave(pStream, pass);
    LoadSave_PtrList(CProjectileManager::Get()._kProjectiles, pStream, pass);
    if (pass == LSP_SAVE)
        pStream->WriteI32(static_cast<uint32_t>(CProjectile::_nSmokeEffects));
    else if (pass == LSP_LOAD)
        CProjectile::_nSmokeEffects = static_cast<int>(pStream->ReadI32());
    g_CameraManager->LoadSave(pStream, pass);
    CCinematicManager::Get().LoadSave(pStream, pass);
    CFactionManager::Get().LoadSave(pStream, pass);
    CAIVOReportManager::Get().LoadSave(pStream, pass);
    CParticleManager::Get().LoadSave(pStream, pass);
    CReportingManager::Get().LoadSave(pStream, pass);
    CAirstrikeChopper::Get().LoadSave(pStream, pass);
    CDisableUI::LoadSaveUI(pStream, pass);
    return true;
}

// Every pass goes over the managers, the objects and the physics. The first tells which objects there are: those of the
// level's own data exist when it is loaded again, the others are made anew by their class's creator.
bool CLoadSaveManager::Save(CBitStream *pStream) {
    _bHasSaved = true;
    // The numbers close up, only the gaps between the level's own objects stay
    uint32_t last = 1;
    CLoadSave::_MaxID = 1;
    uint32_t count = 0;
    for (CLoadSave *p = CLoadSave::s_List; p; p = p->_Next, count++) {
        const uint32_t id = p->_ID >> 1;
        CLoadSave::_MaxID += p->_ID & 1 ? id - last : 1;
        p->_ID = (p->_ID & 1) | CLoadSave::_MaxID * 2;
        last = id;
    }
    pStream->WriteI32(SAVE_BEGIN);
    pStream->WriteI32(SAVE_VERSION);
    pStream->WriteI32(g_CommonNumber);
    pStream->WriteI8(static_cast<unsigned char>(CRulesManager::Get()._Difficulty));
    CLoadSave::_IDBitSize = 0;
    while (CLoadSave::_IDBitSize < 32 && CLoadSave::_MaxID >= 1u << CLoadSave::_IDBitSize)
        CLoadSave::_IDBitSize++;
    pStream->WriteI8(static_cast<unsigned char>(CLoadSave::_IDBitSize));
    pStream->WriteI32(count);
    pStream->WriteI32(CLoadSave::_MaxID);
    LoadSave(pStream, LSP_TYPE_SAVE);
    for (CLoadSave *p = CLoadSave::s_List; p; p = p->_Next) {
        pStream->WriteBits(p->_ID >> 1, CLoadSave::_IDBitSize);
        pStream->WriteBit(p->IsOwned());
        if (p->IsOwned())
            continue;
        // The original writes the creator's number. That depends on the order of the static initialisers, which every
        // compiler and program has of its own: the class's name here.
        const int type = p->GetLoadSaveTypeID();
        pStream->WriteCRC(type >= 0 && type < _LoadSaveCreatorCount ? _LoadSaveCreators[type].crcName : CRC());
    }
    CHavokManager &havok = CHavokManager::Get();
    havok.LoadSave(pStream, LSP_TYPE_SAVE);
    for (const TLoadSavePass pass : {LSP_LINK_SAVE, LSP_SAVE}) {
        LoadSave(pStream, pass);
        for (CLoadSave *p = CLoadSave::s_List; p; p = p->_Next)
            p->LoadSave(pStream, pass);
        havok.LoadSave(pStream, pass);
    }
    const CRandomManager &random = CRandomManager::Get();
    for (const uint32_t seed : {random._resetSeed, random._missionRand._seed, random._aiRand._seed,
                 random._propRand._seed, random._projectileRand._seed})
        pStream->WriteI32(seed);
    pStream->WriteI32(SAVE_END);
    pStream->WriteI32(g_OwnNumber);
    for (const TLoadSavePass pass : {LSP_LINK_SAVE, LSP_SAVE})
        for (CLoadSave *p = CLoadSave::s_OwnList; p; p = p->_Next)
            p->LoadSave(pStream, pass);
    pStream->AlignByte();
    return true;
}

int SaveIDCompare(const void *a, const void *b) {
    const uint32_t x = (*static_cast<CLoadSave *const *>(a))->_ID >> 1, y = (*static_cast<CLoadSave *const *>(b))->_ID >> 1;
    return static_cast<int>(x - y);
}

CLoadSaveManager::TReadable CLoadSaveManager::Check(CBitStream *pStream) {
    const int at = pStream->TellBit();
    const uint32_t begin = pStream->ReadI32(), version = begin == SAVE_BEGIN ? pStream->ReadI32() : 0;
    pStream->SeekBit(at);
    if (begin != SAVE_BEGIN && begin != SAVE_ORIGINAL)
        return s_Last = DAMAGED;
    return s_Last = version == SAVE_VERSION ? READABLE : version < SAVE_VERSION ? OLDER : NEWER;
}

// False: the level is as it was
bool CLoadSaveManager::Begin(CBitStream *pStream) {
    return pStream->ReadI32() == SAVE_BEGIN && pStream->ReadI32() == SAVE_VERSION && pStream->ReadI32() == g_CommonNumber;
}

bool CLoadSaveManager::Load(CBitStream *pStream) {
    _bHasSaved = true;
    CLoadSave::s_bLoading = true;
    CRulesManager::Get()._Difficulty = static_cast<TDifficulty>(pStream->ReadI8());
    CLoadSave::_IDBitSize = pStream->ReadI8();
    const uint32_t count = pStream->ReadI32();
    CLoadSave::CreateCache(pStream->ReadI32() - 1);
    LoadSave(pStream, LSP_TYPE_LOAD);
    std::vector<CLoadSave *> objects;
    bool bComplete = true;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t id = pStream->ReadBits(CLoadSave::_IDBitSize);
        CLoadSave *pObject;
        if (pStream->ReadBit()) {
            pObject = CLoadSave::FindLS(id);
        } else {
            const CRC name = pStream->ReadCRC();
            pObject = nullptr;
            for (int type = 0; type < _LoadSaveCreatorCount && !pObject; type++) {
                if (_LoadSaveCreators[type].crcName != name)
                    continue;
                // the next object gets the number after the highest
                const uint32_t max = CLoadSave::_MaxID;
                CLoadSave::_MaxID = id - 1;
                pObject = _LoadSaveCreators[type].pfCreator();
                CLoadSave::_MaxID = std::max(CLoadSave::_MaxID, max);
            }
        }
        if (pObject)
            objects.push_back(pObject);
        else
            bComplete = false;
    }
    if (bComplete) {
        CHavokManager &havok = CHavokManager::Get();
        havok.LoadSave(pStream, LSP_TYPE_LOAD);
        // The list in the order of the numbers, as it was saved
        std::qsort(objects.data(), objects.size(), sizeof objects[0], SaveIDCompare);
        CLoadSave::s_List = nullptr;
        CLoadSave::s_Last = &CLoadSave::s_List;
        for (CLoadSave *p : objects) {
            p->_Next = nullptr;
            p->_Prev = CLoadSave::s_Last;
            *CLoadSave::s_Last = p;
            CLoadSave::s_Last = &p->_Next;
        }
        if (!objects.empty())
            CLoadSave::_MaxID = objects.back()->_ID >> 1;
        CLoadSave::s_bNoCreating = true;
        for (const TLoadSavePass pass : {LSP_LINK_LOAD, LSP_LOAD}) {
            LoadSave(pStream, pass);
            for (CLoadSave *p : objects)
                p->LoadSave(pStream, pass);
            havok.LoadSave(pStream, pass);
        }
        CRandomManager &random = CRandomManager::Get();
        for (uint32_t *pSeed : {&random._resetSeed, &random._missionRand._seed, &random._aiRand._seed,
                     &random._propRand._seed, &random._projectileRand._seed})
            *pSeed = pStream->ReadI32();
        bComplete = pStream->ReadI32() == SAVE_END;
        // Another copy's own objects are none of ours: they stay as the level has them.
        if (bComplete && pStream->ReadI32() == g_OwnNumber)
            for (const TLoadSavePass pass : {LSP_LINK_LOAD, LSP_LOAD})
                for (CLoadSave *p = CLoadSave::s_OwnList; p; p = p->_Next)
                    p->LoadSave(pStream, pass);
    }
    CLoadSave::FreeCache();
    CLoadSave::s_bNoCreating = false;
    CLoadSave::s_bLoading = false;
    return bComplete;
}

CLoadSaveManager &CLoadSaveManager::Get() {
    static CLoadSaveManager loadsaveManager;
    return loadsaveManager;
}

CLoadSaveManager::CLoadSaveManager() : _LoadSaveCreatorCount(0), _bHasSaved(false) {}

int CLoadSaveManager::AttachCreator(CLoadSave *(*pfCreator)(), CRC crcName) {
    if (_LoadSaveCreatorCount >= 256)
        return -1;
    _LoadSaveCreators[_LoadSaveCreatorCount].crcName = crcName;
    _LoadSaveCreators[_LoadSaveCreatorCount].pfCreator = pfCreator;
    return _LoadSaveCreatorCount++;
}

// As in the original, which has its test the wrong way round; nothing calls it
CLoadSave *(*CLoadSaveManager::GetCreator(int id))() {
    return id >= 0 && id < _LoadSaveCreatorCount ? nullptr : _LoadSaveCreators[_LoadSaveCreatorCount].pfCreator;
}

bool CLoadSaveManager::HasSaved() const {
    return _bHasSaved;
}

void CLoadSaveManager::Setup() {}

void CLoadSaveManager::NumberLevel() {
    const PakScene &scene = GetPakScene();
    const std::vector<ZeroObject *> &objects = scene.GetObjects();
    const auto &tree = scene.GetTree().objects;
    std::unordered_map<const CLoadSave *, bool> known;  // the pak's: whether every copy has it
    const auto saved = [&](size_t i) { return tree[i].type == import::ZERO_OBJECT ? nullptr : static_cast<CGameObject *>(objects[i]); };
    for (size_t i = 0; i < objects.size(); i++)
        if (const CLoadSave *p = saved(i))
            known[p] = false;
    for (const uint32_t i : scene.GetCommon())
        if (const CLoadSave *p = i < objects.size() ? saved(i) : nullptr)
            known[p] = true;
    std::vector<CLoadSave *> first, own;
    std::unordered_set<const CLoadSave *> there;
    for (CLoadSave *p = CLoadSave::s_List; p; p = p->_Next) {
        there.insert(p);
        const auto it = known.find(p);
        const auto *pObject = it == known.end() ? dynamic_cast<const CGameObject *>(p) : nullptr;
        if (it != known.end() ? !it->second : pObject && (pObject->_Flags & ZeroObject::FLAG_OWN))
            own.push_back(p);
    }
    for (const uint32_t i : scene.GetCommon())
        if (CLoadSave *p = i < objects.size() ? saved(i) : nullptr; p && there.contains(p))
            first.push_back(p);
    CLoadSave::NumberLevel(first, own);
    g_CommonNumber = NumberOf(first, CLoadSave::GetMaxID(), false);
    g_OwnNumber = NumberOf(own, static_cast<uint32_t>(own.size()), true);
}

CLoadSaveManager::~CLoadSaveManager() {}

}  // namespace fswth
