#pragma once
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

// The count and the items; with bIterateOnly the items that are there, without a count
template <class T>
void LoadSave_List(ZeroList<T> &kList, CBitStream *pStream, TLoadSavePass pass, bool bIterateOnly) {
    const bool saving = pass == LSP_LINK_SAVE || pass == LSP_SAVE;
    if (saving && !bIterateOnly)
        pStream->WriteBits(kList.GetCount() & 0xffff, 16);
    if (saving || bIterateOnly) {
        for (auto it = kList.GetHead(); it; it++)
            (*it).LoadSave(pStream, pass);
        return;
    }
    kList.RemoveAll();
    for (uint32_t count = pStream->ReadBits(16); count; count--) {
        T kLoad;
        kLoad.LoadSave(pStream, pass);
        kList.Append(kLoad);
    }
}

// Pointers to objects that save themselves; a load appends them
template <class T>
void LoadSave_PtrList(ZeroList<T *> &kList, CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_LINK_SAVE) {
        pStream->WriteI32(kList.GetCount());
        for (auto it = kList.GetHead(); it; it++)
            CLoadSave::SavePtr(pStream, *it);
    } else if (pass == LSP_LINK_LOAD) {
        for (int count = pStream->ReadI32(); count > 0; count--)
            kList.Append(static_cast<T *>(CLoadSave::LoadPtr(pStream)));
    }
}

}  // namespace fswth
