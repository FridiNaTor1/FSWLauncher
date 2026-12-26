#pragma once
#include <type_traits>

#include "fswth/ai/CAIAction.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/cinematics/CEventAnimSetPtr.h"
#include "fswth/cinematics/eventcinematics/CEventAnimSet.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

// The original writes the members of a class one by one in the save pass and reads them back in the same order in the
// load pass. These overloads say how a member of each type is stored, so that one list serves both passes.
inline void LoadSave_Value(CBitStream &kStream, bool bSave, float &fValue) {
    if (bSave)
        kStream.WriteF32(fValue);
    else
        fValue = kStream.ReadF32();
}

inline void LoadSave_Value(CBitStream &kStream, bool bSave, bool &bValue) {
    if (bSave)
        kStream.WriteBit(bValue);
    else
        bValue = kStream.ReadBit();
}

inline void LoadSave_Value(CBitStream &kStream, bool bSave, CRC &kValue) {
    if (bSave)
        kStream.WriteCRC(kValue);
    else
        kValue = kStream.ReadCRC();
}

inline void LoadSave_Value(CBitStream &kStream, bool bSave, ZeroVector3 &kValue) {
    if (bSave)
        kStream.WriteVector3(kValue);
    else
        kValue = kStream.ReadVector3();
}

inline void LoadSave_Value(CBitStream &kStream, bool bSave, ZeroMatrix &kValue) {
    if (bSave)
        kStream.WriteMatrix(kValue);
    else
        kValue = kStream.ReadMatrix();
}

inline void LoadSave_Value(CBitStream &kStream, bool bSave, CAIActionHandle &kValue) {
    kValue.LoadSave(&kStream, bSave ? LSP_SAVE : LSP_LOAD);
}

inline void LoadSave_Value(CBitStream &kStream, bool bSave, CEventAnimSetPtr &kValue) {
    if (bSave)
        CEventAnimSet::Save(&kStream, kValue);
    else
        CEventAnimSet::Load(&kStream, kValue);
}

inline void LoadSave_Value(CBitStream &kStream, bool bSave, CAITeamHandle &kValue) {
    if (bSave)
        kValue.Save(&kStream);
    else
        kValue.Load(&kStream);
}

// An edge of the cell map goes by its name
inline void LoadSave_Value(CBitStream &kStream, bool bSave, CAICellEdge *&pEdge) {
    if (bSave)
        kStream.WriteCRC(pEdge ? pEdge->_Name : CRC());
    else
        pEdge = CAICellmap::Get().FindEdgeByName(kStream.ReadCRC());
}

template <class T, std::enable_if_t<std::is_enum_v<T> || (std::is_integral_v<T> && sizeof(T) == 4), int> = 0>
void LoadSave_Value(CBitStream &kStream, bool bSave, T &kValue) {
    if (bSave)
        kStream.WriteBits(static_cast<uint32_t>(kValue), 32);
    else
        kValue = static_cast<T>(kStream.ReadBits(32));
}

template <class T, size_t N>
void LoadSave_Value(CBitStream &kStream, bool bSave, T (&kValues)[N]) {
    for (T &kValue : kValues)
        LoadSave_Value(kStream, bSave, kValue);
}

// Members stored by value
template <class... T>
void LoadSave_Values(CBitStream *pStream, TLoadSavePass pass, T &...kValues) {
    if (pass == LSP_SAVE || pass == LSP_LOAD)
        (LoadSave_Value(*pStream, pass == LSP_SAVE, kValues), ...);
}

// Members that point to objects with a save ID
template <class... T>
void LoadSave_Pointers(CBitStream *pStream, TLoadSavePass pass, T *&...pObjects) {
    if (pass == LSP_LINK_SAVE)
        (CLoadSave::SavePtr(pStream, pObjects), ...);
    else if (pass == LSP_LINK_LOAD)
        ((pObjects = static_cast<T *>(CLoadSave::LoadPtr(pStream))), ...);
}

}  // namespace fswth
