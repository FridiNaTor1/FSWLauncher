#include "fswth/objects/foliage/CAnimGrass.h"

#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/objects/props/CAnimProp.h"

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CAnimProp,WLDAnimProp,CAnimGrass> g_CAnimGrass("grass");
XBShader *CAnimGrass::s_pShader;

CAnimGrass::CAnimGrass() {}

void CAnimGrass::InitInstance(const WLDAnimProp *pDesc) {
    // The original also makes s_pShader here, but no material gets it
    CAnimProp::InitInstance(pDesc);
    for (ZeroObject *part = GetChild(); part; part = part->GetSibling())
        ModifyMaterials(part->GetChild(), true);
}

bool CAnimGrass::Update(float fDelta) {
    return CAnimProp::Update(fDelta);
}

void CAnimGrass::ModifyMaterials(ZeroObject *pObject, bool bRecursive) {
    for (; pObject && bRecursive; pObject = pObject->GetSibling())
        ModifyMaterials(pObject->GetChild(), true);
}

}  // namespace fswth
