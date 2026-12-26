#include "fswth/objects/buildings/Building.h"

#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/sound/CSoundMap.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

const ZeroRttiInfo CBuilding::rtti("CBuilding");

// The level itself: its tiles, houses and everything else that stands still
CBuilding::CBuilding() {}

CBuilding::~CBuilding() {
    RemoveRigidBodies(this, true);
}

void CBuilding::InitInstance(const WLDWorld *pDesc) {
    CSceneManager &scene = CSceneManager::Get();
    LoadMesh(this, pDesc->mesh, false);
    static char cellFile[] = "level.cell";
    CAICellmap::Get().Load(cellFile);
    scene.LoadOccluders("level.occ", ZeroVideo::GetVideo()->_pCamera, ZeroVideo::GetVideo());
    CSoundMap::Get().Load("level.smp");
    for (const char *file : {"level.cell", "level.occ", "level.smp"})
        DeleteTMP(CRC(file));
    FlushTMP();
    for (ZeroObject *part = GetChild(); part; part = part->GetSibling()) {
        if (!(part->_Flags & 0x200) || part->id == CRC(0x31bb6fafu))
            continue;
        scene.AddSceneObject(part, 2);
        ZeroList<ZeroObject *> rubble;
        scene.CollectByFlags(part, 0x4000, rubble);
        for (auto *node = rubble.first; node; node = node->next)
            CSpawnManager::Get()._CubbyRubbleLocators.Append(node->info);
        CHavokManager::Get().InitInstance(part, pDesc->mesh, 0);
    }
    ZeroList<ZeroObject *> occluders;
    scene.CollectByFlags(this, 0x2000, occluders);
    for (auto *node = occluders.first; node; node = node->next)
        scene.CreateDynamicOccluder(node->info);
    id = pDesc->mesh;
    scene.SetWorldRoot(this);
}

CRC CBuilding::GetRttiTypeID() {
    return rtti.GetTypeID();  // inlined
}

bool CBuilding::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || CGameObject::IsTypeID(idcrc);
}

CRC CBuilding::GetTypeID() const {
    return rtti.GetTypeID();
}

}  // namespace fswth
