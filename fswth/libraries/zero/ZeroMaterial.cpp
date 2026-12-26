#include "fswth/libraries/zero/ZeroMaterial.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

int ZeroMaterial::s_StateVersionLookup[10][2] = {{0, 0}, {1, 0}, {3, 1}, {0, 0}, {3, 0}, {0, 0}, {2, 0}, {8, 0}, {8, 0}, {8, 0}};

unsigned int ALLOCFLAG_SURFACEMATRIX(int stage) {
    return 1u << (stage + 4);
}

ZeroMaterialDesc::ZeroMaterialDesc(ZeroMaterial *pMaterial)
    : crc(pMaterial->id), attrib(pMaterial->_Attrib), attribFlags(pMaterial->_AttribFlags), nTextures(0) {
    // As in the original the count is the number of the last texture, one too low
    for (int i = 0; i < 8; i++) {
        pTextures[i] = pMaterial->_pTextures[i];
        if (pTextures[i])
            nTextures = i;
    }
}

ZeroMaterial::ZeroMaterial()
    : _pTextures{}, surfaceMatrix{}, _Diffuse(0xffffffff), allocFlags(0), _Attrib(0u), _AttribFlags(0), _fvf(0),
      _NumTextures(0) {
    SetStateGroup(g_pDefaultStates);
    SetTexGroup(g_pDefaultTexGroup);
}

ZeroMaterial::ZeroMaterial(CLoadData *data) {
    UNPORTED("ZeroMaterial::ZeroMaterial");  // of the pak's data: answered by ZeroLoad.h
}

ZeroMaterial::ZeroMaterial(const ZeroMaterial &mtl) : ZeroUnknown(mtl) {
    *this = mtl;
    ref = 1;
    // The matrices still belong to the first one
    allocFlags &= 0xf;
}

ZeroMaterial::~ZeroMaterial() {
    for (int i = 0; i < 8; i++)
        if (allocFlags & ALLOCFLAG_SURFACEMATRIX(i))
            delete surfaceMatrix[i];
}

void ZeroMaterial::Create(const ZeroMaterialDesc &Desc) {
    id = Desc.crc;
    _Attrib = Desc.attrib;
    _AttribFlags = Desc.attribFlags;
    _NumTextures = Desc.nTextures;
    for (int i = 0; i < 8; i++)
        _pTextures[i] = Desc.pTextures[i];
    SetStateGroup(ZeroStateGroup::Create(_Attrib.flags, g_DefaultRStates, g_TexStatesWrap, g_TexStatesWrap,
            g_TexStatesWrap, g_TexStatesWrap));
    SetTexGroup(Desc.nTextures < 5 ? ZeroTexGroup::Create(Desc.pTextures, Desc.nTextures) : nullptr);
}

void ZeroMaterial::ReplaceTexture(CRC OriginalCRC, ZeroSurface *pReplacement) {
    _Known.Change();
    for (ZeroTexGroup *&pGroup : _pTexGroups) {
        if (!pGroup)
            continue;
        ZeroSurface *pNew[4];
        bool found = false;
        for (int i = 0; i < 4; i++) {
            pNew[i] = pGroup->_pTextures[i];
            if (pNew[i] && pNew[i]->id == OriginalCRC) {
                pNew[i] = pReplacement;
                found = true;
            }
        }
        if (found)
            pGroup = ZeroTexGroup::Create(pNew[0], pNew[1], pNew[2], pNew[3]);
    }
}

void ZeroMaterial::AttachSurfaceMatrix(ZeroMatrix *matrixArg, int stage) {
    const unsigned int flag = ALLOCFLAG_SURFACEMATRIX(stage);
    if (allocFlags & flag)
        delete surfaceMatrix[stage];
    allocFlags &= ~flag;
    surfaceMatrix[stage] = matrixArg;
}

ZeroMatrix *ZeroMaterial::AllocateSurfaceMatrix(int stage) {
    const unsigned int flag = ALLOCFLAG_SURFACEMATRIX(stage);
    if (allocFlags & flag)
        delete surfaceMatrix[stage];
    allocFlags |= flag;
    surfaceMatrix[stage] = new ZeroMatrix;
    return surfaceMatrix[stage];
}

bool ZeroMaterial::ValidateFormat(uint32_t Format) {
    if (_fvf == 0)
        return true;
    return (~Format & _fvf & 0xfffff0ff) == 0 && (_fvf & 0xf00) <= (Format & 0xf00) &&
        (_fvf & 0xc0) <= (Format & 0xc0);
}

ZeroMaterial *ZeroMaterial::UseDefaultMaterial() {
    UNPORTED_RETURN("ZeroMaterial::UseDefaultMaterial", ZeroMaterial *);  // inlined
}

AttribData ZeroMaterial::GetAttrib() {
    return _Attrib;  // inlined
}

uint32_t ZeroMaterial::GetAttribFlags() {
    return _AttribFlags;  // inlined
}

void ZeroMaterial::SetAttrib(AttribData value) {
    _Attrib = value;  // inlined
}

void ZeroMaterial::SetAttrib(uint32_t attrib) {
    _Attrib.value = attrib;  // inlined
}

void ZeroMaterial::SetAttribFlags(uint32_t value) {
    _AttribFlags = value;  // inlined
}

uint32_t ZeroMaterial::GetFVF() {
    return _fvf;  // inlined
}

ZeroStateGroup *ZeroMaterial::GetStateGroup(uint32_t version) {
    return _pStateGroups[version];  // inlined
}

ZeroStateGroup *ZeroMaterial::GetStateGroup() {
    return _pStateGroups[0];  // inlined
}

ZeroTexGroup *ZeroMaterial::GetTexGroup(uint32_t version) {
    return _pTexGroups[version];  // inlined
}

ZeroTexGroup *ZeroMaterial::GetTexGroup() {
    return _pTexGroups[0];  // inlined
}

ZeroSurface *ZeroMaterial::GetTexture(int i) {
    return _pTextures[i];  // inlined
}

ZeroSurface *const *ZeroMaterial::GetTextures() {
    return _pTextures;  // inlined
}

int ZeroMaterial::GetNumTextures() {
    return _NumTextures;  // inlined
}

ZeroMatrix *ZeroMaterial::GetTexturesMatrix(int stage) {
    return surfaceMatrix[stage];  // inlined
}

void ZeroMaterial::SetTexGroup(ZeroTexGroup *pGroup) {
    _Known.Change();
    for (ZeroTexGroup *&p : _pTexGroups)  // inlined
        p = pGroup;
}

void ZeroMaterial::SetTexGroup(ZeroTexGroup *pGroup, uint32_t version) {
    _Known.Change();
    _pTexGroups[version] = pGroup;  // inlined
}

void ZeroMaterial::SetStateGroup(ZeroStateGroup *pGroup) {
    _Known.Change();
    for (ZeroStateGroup *&p : _pStateGroups)  // inlined
        p = pGroup;
}

void ZeroMaterial::SetStateGroup(ZeroStateGroup *pGroup, uint32_t version) {
    _Known.Change();
    _pStateGroups[version] = pGroup;  // inlined
}

ZeroSurface *ZeroMaterial::GetTextureFromGroup(uint32_t version, int i) {
    return _pTexGroups[version]->_pTextures[i];  // inlined
}

ZeroSurface *const *ZeroMaterial::GetTexturesFromGroup(uint32_t version) {
    return _pTexGroups[version]->_pTextures;  // inlined
}

int ZeroMaterial::GetNumTexturesFromGroup(uint32_t version) {
    return _pTexGroups[version]->_nTextures;  // inlined
}

const ZeroColor &ZeroMaterial::GetDiffuse() const {
    return _Diffuse;  // inlined
}

void ZeroMaterial::SetDiffuse(const ZeroColor &value) {
    _Diffuse = value;  // inlined
}

uint32_t ZeroMaterial::CalcStateVersion(TGfxMode, uint32_t) {
    UNPORTED_RETURN("ZeroMaterial::CalcStateVersion", uint32_t);  // inlined
}

void ZeroMaterial::FixUp(CLoadData *data) {}

void ZeroMaterial::AttachShader(const VertexProgram *pVSH, const PixelProgram *pPSH, uint32_t ZeroFmt) {}

void ZeroMaterial::AttachShader(ZeroShader *pShader, uint32_t Caps) {}

void ZeroMaterial::AttachShader(uint32_t VSH, const PixelProgram *pPSH, uint32_t ZeroFmt) {}

void ZeroMaterial::AttachShader(const VertexProgram *pVSH, uint32_t PSH, uint32_t ZeroFmt) {}

void ZeroMaterial::AttachShader(uint32_t VSH, uint32_t PSH) {}

AttribData::AttribData(MaterialTypes Type, MaterialFlags Flags, MaterialData Data, unsigned char Arg)
    : value(static_cast<unsigned int>(Flags) | static_cast<unsigned int>(Type) << 8 |
          static_cast<unsigned int>(Data) << 16 | static_cast<unsigned int>(Arg) << 24) {}  // inlined
AttribData::AttribData(const unsigned int v) : value(v) {}  // inlined
AttribData::AttribData() : value(0) {}  // inlined
bool AttribData::operator==(const AttribData &o) {
    return value == o.value;  // inlined
}

bool AttribData::operator!=(const AttribData &o) {
    return value != o.value;  // inlined
}

ZeroMaterialDesc::ZeroMaterialDesc(const ZeroMaterialDesc &Desc)
    : crc(Desc.crc), attrib(Desc.attrib), attribFlags(Desc.attribFlags), nTextures(Desc.nTextures) {
    for (int i = 0; i < 8; i++)
        pTextures[i] = i < nTextures ? Desc.pTextures[i] : nullptr;
}

ZeroMaterialDesc::ZeroMaterialDesc(CRC crcName, AttribData Attrib, uint32_t Flags, ZeroSurface *const *pTex, int n)
    : crc(crcName), attrib(Attrib), attribFlags(Flags), nTextures(n) {
    for (int i = 0; i < 8; i++)
        pTextures[i] = i < n ? pTex[i] : nullptr;
}

uint32_t ZeroMaterial::GetRenderPriority(ZeroObject &Obj, unsigned int &bucket, bool bMerged) {
    bucket = 0;
    return 0;
}

}  // namespace fswth
