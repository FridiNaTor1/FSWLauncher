#include "fswth/libraries/menu/controls/CUIControl.h"

#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static ZeroRenderState renderStatesZDisable[8] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771), ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0), ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
short CUIControl::_currentID;
[[maybe_unused]] static ZeroMaterial *pMaterial;

CUIControl::CUIControl()
    : _mat(GetIdentityMatrix()), _ModelToScreen(GetNullMatrix()), _color(ZeroColor::WHITE), _typeName(0),
      _nameCRC("none"), _width(0.0f), _height(0.0f), _childOffset(0.0f), _childXOffset(0.0f),
      _visibleCallBack(nullptr), _updateCallBack(nullptr), _renderCallBack(nullptr), _visibleCallbackCRC("none"),
      _updateCallbackCRC("none"), _renderCallbackCRC("none"), _visibleFlag(0), _type(0), _horizJustification(1),
      _vertJustification(1), _horizAnchor(0), _verticalAnchor(0), _pParent(nullptr), _ID(_currentID++), _times(0),
      _bReadOnly(false), _bChanged(false), _bSelected(false), _bPositionalAnimation(false), _bColorAnimation(false),
      _bSelectable(true), _bDragSelect(true), _bVisible(false), _bHidden(false), _bDirtyMatrix(true),
      _scaleVector(1.0f, 1.0f, 1.0f), _dataID(0) {}

CUIControl::~CUIControl() {
    _ControlList.DeleteAll();
}

void CUIControl::SetNameCRC(CRC nameCRC) {
    _nameCRC = nameCRC;
}

void CUIControl::SetPosition(ZeroVector3 &pos) {
    _mat.posit___.x = pos.x;
    _mat.posit___.y = pos.y;
    _mat.posit___.z = pos.z;
    _mat.posit___.w = 1.0f;
}

void CUIControl::SetRotation(ZeroVector3 &rotVector, float angle) {
    const float s = std::sin(angle * 0.5f);
    ZeroQuaternion q;
    q.x = s * rotVector.x;
    q.y = s * rotVector.y;
    q.z = s * rotVector.z;
    q.s = std::cos(angle * 0.5f);
    SetRotation(q);
}

void CUIControl::SetRotation(ZeroQuaternion &q) {
    const ZeroVector3 pos = _mat.posit___;
    _mat = GetIdentityMatrix();
    _mat.SetRotation(q, pos);
}

void CUIControl::SetScale(float scale) {
    _scaleVector.x = scale;
    _scaleVector.y = scale;
    _scaleVector.z = scale;
}

void CUIControl::SetScale(float xScale, float yScale, float zScale) {
    _scaleVector.x = xScale;
    _scaleVector.y = yScale;
    _scaleVector.z = zScale;
}

void CUIControl::SetWidth(float width) {
    _width = width;
}

void CUIControl::SetHeight(float height) {
    _height = height;
}

void CUIControl::SetColor(ZeroColor &color) {
    _color = color;
}

void CUIControl::SetAlpha(unsigned char alpha) {
    _color.a = alpha;
}

void CUIControl::SetMatrix(ZeroMatrix &matrix) {
    _mat = matrix;
}

void CUIControl::SetSelected(bool flag, int x, int y) {
    _bSelected = flag;
    for (auto it = _ControlList.GetHead(); it; ++it)
        if (*it)
            (*it)->SetSelected(_bSelected, 0, 0);
}

void CUIControl::SetVisibleCallback(bool (*pvisibleCallback)(unsigned int, CUIControl *)) {
    _visibleCallBack = pvisibleCallback;
}

void CUIControl::SetUpdateCallback(void (*pupdateCallback)(unsigned int, CUIControl *, bool, unsigned int)) {
    _updateCallBack = pupdateCallback;
}

void CUIControl::SetVisibleCRC(CRC visible) {
    _visibleCallbackCRC = visible;
    _visibleCallBack = visible == CRC("none") ? nullptr : CUIDataRegistry::Get().GetVisibleCallback(visible);
}

void CUIControl::SetUpdateCRC(CRC update) {
    _updateCallbackCRC = update;
    _updateCallBack = update == CRC("none") ? nullptr : CUIDataRegistry::Get().GetUpdateCallback(update);
}

void CUIControl::SetRenderCRC(CRC render) {
    _renderCallbackCRC = render;
    _renderCallBack = render == CRC("none") ? nullptr : CUIDataRegistry::Get().GetRenderCallback(render);
}

ZeroColor CUIControl::GetColor() {
    return _color;
}

ZeroMatrix &CUIControl::GetMatrix() {
    return _mat;
}

void CUIControl::GetCurrentMatrix(ZeroMatrix &currentMatrix) {
    ZeroList<CUIControl *> parents;
    for (CUIControl *p = _pParent; p; p = p->_pParent)
        parents.Append(p);
    ZeroMatrix result = GetIdentityMatrix();
    for (auto it = parents.GetHead(); it; ++it)
        (*it)->MultiplyMatrices(result, result, (*it)->GetMyChildOffset());
    currentMatrix = result;
}

float CUIControl::GetMyChildOffset() {
    float offset = 0.0f;
    if (_pParent)
        for (auto it = _pParent->_ControlList.GetHead(); it && *it != this; ++it)
            offset += _pParent->_childOffset;
    return offset;
}

float CUIControl::GetMyChildXOffset() {
    float offset = 0.0f;
    if (_pParent)
        for (auto it = _pParent->_ControlList.GetHead(); it && *it != this; ++it)
            offset += _pParent->_childXOffset;
    return offset;
}

float CUIControl::GetWidth() {
    return _width;
}

float CUIControl::GetHeight() {
    return _height;
}

ZeroVector3 &CUIControl::GetPosition() {
    return _mat.posit___;
}

float CUIControl::GetXPosition() {
    return _mat.posit___.x;
}

float CUIControl::GetYPosition() {
    return _mat.posit___.y;
}

float CUIControl::GetZPosition() {
    return _mat.posit___.z;
}

float CUIControl::GetXScale() {
    return _scaleVector.x;
}

float CUIControl::GetYScale() {
    return _scaleVector.y;
}

float CUIControl::GetZScale() {
    return _scaleVector.z;
}

float CUIControl::GetYaw() {
    return 0.0f;
}

float CUIControl::GetPitch() {
    return 0.0f;
}

float CUIControl::GetRoll() {
    return 0.0f;
}

void CUIControl::GetExtents(ZeroVector3 &Min, ZeroVector3 &Max) {
    const float width = GetWidth();
    const float height = GetHeight();
    const ZeroVector3 from = _ModelToScreen.TransformVector(0.0f, 0.0f, 0.0f);
    const ZeroVector3 to = _ModelToScreen.TransformVector(width, height, 0.0f);
    if (to.x > Max.x)
        Max.x = to.x;
    if (to.y > Max.y)
        Max.y = to.y;
    if (from.x < Min.x)
        Min.x = from.x;
    if (from.y < Min.y)
        Min.y = from.y;
    if (width >= 0.001f && height >= 0.0001f)
        for (auto it = _ControlList.GetHead(); it; ++it)
            (*it)->GetExtents(Min, Max);
}

bool CUIControl::IsSelected() {
    return _bSelected;
}

bool CUIControl::Visible(unsigned int dt, bool bUpdate) {
    if (bUpdate) {
        switch (_visibleFlag) {
            case 0:
                _bVisible = true;
                break;
            case 1:
                _bVisible = _visibleCallBack ? _visibleCallBack(dt, this) : true;
                break;
            case 2:
                _bVisible = _bSelected;
                break;
            case 3:
                _bVisible = !_bSelected;
                break;
            default:
                _bVisible = false;
        }
    }
    return _bVisible;
}

void CUIControl::Update(unsigned int dt) {
    for (auto it = _ControlList.GetHead(); it; ++it)
        if (*it)
            (*it)->Update(dt);
}

const ZeroVector3 CUIControl::GetPositionOffset() const {
    return ZeroVector3(0.0f, 0.0f, 0.0f);
}

bool CUIControl::GetPositionalAnimationFlag() const {
    return false;
}

unsigned int CUIControl::GetPositionalAnimationSpeed() {
    return 0;
}

const ZeroColor CUIControl::GetColorOffset() const {
    return ZeroColor(0u);
}

bool CUIControl::GetColorAnimationFlag() const {
    return false;
}

unsigned int CUIControl::GetColorAnimationSpeed() {
    return 0;
}

void CUIControl::Render(ZeroCamera *pCam, ZeroMatrix &Matrix) {}

void CUIControl::MultiplyMatrices(ZeroMatrix &returnMatrix, const ZeroMatrix &parentMatrix, float currentChildOffset) {
    ZeroVector3 position(_mat.posit___.x, _mat.posit___.y + currentChildOffset, _mat.posit___.z);
    HandleJustification(position, parentMatrix);
    HandleAnchoring(position, parentMatrix);
    ZeroMatrix scale = GetIdentityMatrix();
    scale.front___.x *= _scaleVector.x;
    scale.up___.y *= _scaleVector.y;
    scale.right___.z *= _scaleVector.z;
    ZeroMatrix translation = GetIdentityMatrix();
    translation.posit___ = ZeroVector4(position, 1.0f);
    returnMatrix = scale * translation * parentMatrix;
}

void CUIControl::UpdateHeirarchy(unsigned int dt, const ZeroMatrix &parentMatrix, float currentChildOffset, bool bCallBack) {
    if (bCallBack && _updateCallBack)
        _updateCallBack(dt, this, _bSelected, _times++);
    _bDirtyMatrix = true;
    if (!Visible(ZeroTime::GetVisTime()._lCurrentStep, true) || _bHidden)
        return;
    if (_bDirtyMatrix) {
        MultiplyMatrices(_ModelToScreen, parentMatrix, currentChildOffset);
        _bDirtyMatrix = false;
    }
    ZeroMatrix matrix = _ModelToScreen;
    float childOffset = 0.0f;
    for (auto it = _ControlList.GetHead(); it; ++it) {
        if (!*it)
            continue;
        (*it)->UpdateHeirarchy(dt, matrix, childOffset, bCallBack);
        if ((*it)->Visible(0, true)) {
            if (_childOffset > 0.0f)
                childOffset += _scaleVector.y * _childOffset;
            if (_childXOffset > 0.0f)
                matrix.posit___.x += _childXOffset;
        }
    }
}

void CUIControl::RenderHeirarchy(ZeroCamera *pCam, bool bFromRenderfunction) {
    if (!Visible(0, false) || _bHidden || _bDirtyMatrix || !pCam)
        return;
    if (_renderCallBack && !bFromRenderfunction) {
        _renderCallBack(this, _ModelToScreen, pCam, 0.0f);
        return;
    }
    Render(pCam, _ModelToScreen);
    for (auto it = _ControlList.GetHead(); it; ++it)
        if (*it && (*it)->Visible(0, false))
            (*it)->RenderHeirarchy(pCam, false);
}

void CUIControl::RenderOutline(ZeroCamera *pCam, ZeroMatrix &parentMatrix) {
    if (_bHidden)
        return;
    const float width = _ModelToScreen.front___.GetLength() * GetWidth() * 0.5f;
    const float height = _ModelToScreen.up___.GetLength() * GetHeight() * 0.5f;
    const float screenWidth = static_cast<float>(ZeroVideo::GetVideo()->GetWidth());
    const float screenHeight = static_cast<float>(ZeroVideo::GetVideo()->GetHeight());
    ZeroMatrix centre = GetIdentityMatrix();
    centre.posit___ = ZeroVector4(width, height, 0.0f, 1.0f);
    const ZeroMatrix matrix = centre * _ModelToScreen;
    ZeroVector3 corners[4] = {ZeroVector3(-width, -height, 0.0f), ZeroVector3(width, -height, 0.0f),
            ZeroVector3(width, height, 0.0f), ZeroVector3(-width, height, 0.0f)};
    for (ZeroVector3 &corner : corners) {
        const ZeroVector3 p = matrix.TransformVector(corner);
        corner = ZeroVector3(p.z * (1.0f / screenHeight), (0.0f - (p.y * (1.0f / screenHeight) - 0.5f)) * 2.0f,
                (1.0f / screenWidth * p.x - 0.5f) * (1.0f / screenHeight * screenWidth) * 2.0f);
    }
    for (int i = 0; i < 4; i++)
        DrawMyLine(pCam, ZeroColor::WHITE, corners[i], corners[(i + 1) & 3]);
    for (auto it = _ControlList.GetHead(); it; ++it)
        (*it)->RenderOutline(pCam, parentMatrix);
}

ZeroMaterial *CUIControl::GetLineZDisableMaterial() {
    if (!pMaterial) {
        pMaterial = ZeroVideo::GetVideo()->CreateMaterial(ZeroMaterialDesc("LineNoZMtl", AttribData(0xf0u), 0, nullptr, 0));
        pMaterial->SetStateGroup(ZeroStateGroup::Create(0xf0, renderStatesZDisable, g_TexStatesVColor, nullptr, nullptr, nullptr));
    }
    return pMaterial;
}

void CUIControl::CleanZDisableMaterial() {
    if (pMaterial)
        pMaterial->Release();
    pMaterial = nullptr;
}

void CUIControl::DrawMyLine(ZeroCamera *pCam, ZeroColor color, ZeroVector3 &p0, ZeroVector3 &p1) {
    ZeroRenderDescriptor desc;
    ZeroMaterial *material = GetLineZDisableMaterial();
    desc.format = 0x10;
    desc.primitive = ZERO_PRIMITIVE_LINESTRIP;
    desc.vertexCount = 2;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    rec.AddVertexPos(p0);
    rec.AddVertexColor(color);
    rec.AddVertexPos(p1);
    rec.AddVertexColor(color);
    desc.Unlock();
    ZeroMatrix matrix = GetIdentityMatrix();
    matrix.posit___.x = 1.58f;
    ZeroVideo::GetVideo()->SetMatrices(&matrix, 1);
    ZeroVideo::GetVideo()->Render(desc, material);
}

void CUIControl::AddChild(CUIControl *pChild) {
    pChild->_pParent = this;
    _ControlList.Append(pChild);
}

CUIControl *CUIControl::GetSelectedControl(ZeroVector3 vPos) {
    CUIControl *pSelected = nullptr;
    ZeroVector3 Min(1e7f, 1e7f, 1e7f), Max(-1e7f, -1e7f, -1e7f);
    GetExtents(Min, Max);
    if (vPos.x > Min.x && vPos.x < Max.x && vPos.y > Min.y && vPos.y < Max.y)
        pSelected = this;
    for (auto it = _ControlList.GetHead(); it; ++it) {
        CUIControl *pChild = (*it)->GetSelectedControl(vPos);
        if (pChild && pChild->Visible(0, true))
            pSelected = pChild;
    }
    return pSelected;
}

CUIControl *CUIControl::GetChild(int index) {
    if (index > _ControlList.count)
        return nullptr;
    int i = 0;
    for (auto it = _ControlList.GetHead(); it; ++it, i++)
        if (*it && i == index)
            return *it;
    return nullptr;
}

bool CUIControl::InBox(ZeroVector3 &Pos) {
    ZeroVector3 Min(1e7f, 1e7f, 1e7f), Max(-1e7f, -1e7f, -1e7f);
    GetExtents(Min, Max);
    return Min.x < Pos.x && Pos.x < Max.x && Min.y < Pos.y && Pos.y < Max.y;
}

ZeroVector3 CUIControl::ToRelative(ZeroVector3 vPos) {
    ZeroMatrix current;
    GetCurrentMatrix(current);
    return ZeroVector3(vPos.x - current.posit___.x, vPos.y - current.posit___.y, vPos.z - current.posit___.z);
}

ZeroVector3 CUIControl::ToWorldSpace(ZeroVector3 vPos, float fScreenWidth, float fScreenHeight, float fWidth, float fHeight) {
    return ZeroVector3(vPos.x, (fScreenHeight - vPos.y - fHeight * 0.5f) * (1.0f / fScreenHeight) * 2.0f - 1.0f,
            ((fWidth * 0.5f + vPos.x) / fScreenWidth * 2.0f - 1.0f) * (1.0f / fScreenHeight) * fScreenWidth);
}

ZeroMatrix CUIControl::ToWorldSpace(ZeroMatrix &mat, float fScreenWidth, float fScreenHeight, float fWidth, float fHeight) {
    ZeroMatrix result = mat;
    result.posit___.x = mat.posit___.z;
    result.posit___.y = mat.posit___.y * (1.0f / fScreenHeight) * 2.0f;
    result.posit___.z = mat.posit___.x / fScreenWidth * (1.0f / fScreenHeight) * fScreenWidth * 2.0f;
    return result;
}

void CUIControl::Load(ZeroFile *file, CUIControl *pParent) {
    file->Read32(&_mat, 4, 16);
    file->Read8(&_type, 1, 1);
    file->Read32(&_typeName, 4, 1);
    file->Read32(&_nameCRC, 4, 1);
    file->Read32(&_width, 4, 1);
    file->Read32(&_height, 4, 1);
    file->Read8(&_color, 1, 4);
    file->Read32(&_visibleCallbackCRC, 4, 1);
    file->Read32(&_updateCallbackCRC, 4, 1);
    file->Read32(&_renderCallbackCRC, 4, 1);
    SetRenderCRC(_renderCallbackCRC);
    SetUpdateCRC(_updateCallbackCRC);
    SetVisibleCRC(_visibleCallbackCRC);
    uint32_t flags = 0;
    file->Read32(&flags, 4, 1);
    _bReadOnly = flags & 1;
    _bChanged = flags & 2;
    _bSelected = flags & 4;
    _bPositionalAnimation = flags & 8;
    _bColorAnimation = flags & 0x10;
    _bSelectable = flags & 0x20;
    _bDragSelect = flags & 0x40;
    _bVisible = flags & 0x80;
    _bHidden = flags & 0x100;
    _bDirtyMatrix = flags & 0x200;
    file->Read8(&_visibleFlag, 1, 1);
    int children = 0;
    file->Read32(&children, 4, 1);
    file->Read8(&_horizJustification, 1, 1);
    file->Read8(&_vertJustification, 1, 1);
    file->Read32(&_childOffset, 4, 1);
    file->Read32(&_childXOffset, 4, 1);
    file->Read32(&_dataID, 4, 1);
    for (int i = 0; i < children; i++) {
        unsigned char type = 0;
        file->Read8(&type, 1, 1);
        CUIControl *pControl = CUIMenuManager::CreateControl(type);
        if (!pControl) {
            std::fprintf(stderr, "Ten Hammers: menu control of unknown type %d\n", type);
            break;
        }
        pControl->Load(file, this);
        _ControlList.Append(pControl);
    }
    _pParent = pParent;
}

void CUIControl::Duplicate(CUIControl *pControl) {
    if (!pControl)
        return;
    DuplicateMembers(pControl);
    for (auto it = _ControlList.GetHead(); it; ++it) {
        CUIControl *pChild = CUIMenuManager::CreateControl((*it)->_type);
        (*it)->Duplicate(pChild);
        pControl->AddChild(pChild);
    }
}

void CUIControl::DuplicateMembers(CUIControl *pControl) {
    pControl->_mat = _mat;
    pControl->_ModelToScreen = _ModelToScreen;
    pControl->_bReadOnly = _bReadOnly;
    pControl->_bChanged = _bChanged;
    pControl->_bSelected = _bSelected;
    pControl->_bPositionalAnimation = _bPositionalAnimation;
    pControl->_bColorAnimation = _bColorAnimation;
    pControl->_bSelectable = _bSelectable;
    pControl->_bDragSelect = _bDragSelect;
    pControl->_bVisible = _bVisible;
    pControl->_bHidden = _bHidden;
    pControl->_bDirtyMatrix = _bDirtyMatrix;
    pControl->_type = _type;
    pControl->_typeName = _typeName;
    pControl->_nameCRC = _nameCRC;
    pControl->_width = _width;
    pControl->_height = _height;
    pControl->_color = _color;
    pControl->_visibleCallBack = _visibleCallBack;
    pControl->_updateCallBack = _updateCallBack;
    pControl->_visibleCallbackCRC = _visibleCallbackCRC;
    pControl->_updateCallbackCRC = _updateCallbackCRC;
    pControl->_visibleFlag = _visibleFlag;
    pControl->_horizJustification = _horizJustification;
    pControl->_vertJustification = _vertJustification;
    pControl->_childOffset = _childOffset;
    pControl->_childXOffset = _childXOffset;
    pControl->_dataID = _dataID;
}

void CUIControl::RemoveChild(CUIControl *pControl) {
    _ControlList.Remove(pControl);
}

void CUIControl::RemoveAllChildren() {
    _ControlList.DeleteAll();
}

void CUIControl::SetHorizJustification(unsigned char justify) {
    _horizJustification = justify;
}

unsigned char CUIControl::GetHorizJustification() {
    return _horizJustification;
}

void CUIControl::SetVertJustification(unsigned char justify) {
    _vertJustification = justify;
}

unsigned char CUIControl::GetVertJustification() {
    return _vertJustification;
}

int CUIControl::GetIndex() {
    return _pParent ? _pParent->GetIndexOfChild(this) : -1;
}

int CUIControl::GetIndexOfChild(CUIControl *pControl) {
    if (!pControl)
        return -1;
    int index = 0;
    for (auto it = _ControlList.GetHead(); it; ++it, index++)
        if (*it == pControl)
            return index;
    return -1;
}

ZeroVector3 &CUIControl::HandleJustification(ZeroVector3 &vect, const ZeroMatrix &parentMatrix) {
    if (_horizJustification == 0)
        vect.x -= GetWidth() * _scaleVector.x * 0.5f;
    else if (_horizJustification == 2)
        vect.x -= GetWidth() * _scaleVector.x;
    if (_vertJustification == 0)
        vect.y -= GetHeight() * _scaleVector.y * 0.5f;
    else if (_vertJustification == 2)
        vect.y -= GetHeight() * _scaleVector.y;
    return vect;
}

ZeroVector3 &CUIControl::HandleAnchoring(ZeroVector3 &vect, const ZeroMatrix &parentMatrix) {
    if (!_pParent)
        return vect;
    const float screenWidth = static_cast<float>(ZeroVideo::GetVideo()->GetWidth());
    if (_horizAnchor == 1)
        vect.x += (_pParent->_type == 3 ? screenWidth : _pParent->GetWidth()) * _scaleVector.x;
    if (_verticalAnchor == 1) {
        if (_pParent->_type == 3)
            vect.x += screenWidth * _scaleVector.x;  // the original's
        else
            vect.y += _pParent->GetHeight() * _scaleVector.y;
    }
    return vect;
}

void CUIControl::ResetTimes() {
    _times = 0;
    for (auto it = _ControlList.GetHead(); it; ++it)
        (*it)->ResetTimes();
}

void CUIControl::SetChanged(bool bChanged) {
    _bChanged = bChanged;
    for (auto it = _ControlList.GetHead(); it; ++it)
        (*it)->SetChanged(bChanged);
}

void CUIControl::SetReadOnly(bool bReadOnly) {
    _bReadOnly = bReadOnly;
    for (auto it = _ControlList.GetHead(); it; ++it)
        (*it)->SetReadOnly(bReadOnly);
}

void CUIControl::SetTypeName(CRC value) {
    _typeName = value;  // inlined
}

void CUIControl::SetVisibleFlag(unsigned char value) {
    _visibleFlag = value;  // inlined
}

void CUIControl::SetYaw(float) {
    UNPORTED("CUIControl::SetYaw");  // inlined
}

void CUIControl::SetPitch(float) {
    UNPORTED("CUIControl::SetPitch");  // inlined
}

void CUIControl::SetRoll(float) {
    UNPORTED("CUIControl::SetRoll");  // inlined
}

void CUIControl::SetRenderCallback(void (*value)(CUIControl *, ZeroMatrix &, ZeroCamera *, float)) {
    _renderCallBack = value;  // inlined
}

void CUIControl::SetParent(CUIControl *value) {
    _pParent = value;  // inlined
}

void CUIControl::SetID(short value) {
    _ID = value;  // inlined
}

void CUIControl::SetChildOffset(float value) {
    _childOffset = value;  // inlined
}

void CUIControl::SetChildXOffset(float value) {
    _childXOffset = value;  // inlined
}

void CUIControl::SetHorizAnchor(unsigned char value) {
    _horizAnchor = value;  // inlined
}

void CUIControl::SetVertAnchor(unsigned char value) {
    _verticalAnchor = value;
}

unsigned char CUIControl::GetType() {
    return _type;  // inlined
}

CRC CUIControl::GetTypeName() {
    return _typeName;  // inlined
}

CRC CUIControl::GetNameCRC() {
    return _nameCRC;  // inlined
}

CRC CUIControl::GetVisibleCRC() {
    return _visibleCallbackCRC;
}

CRC CUIControl::GetUpdateCRC() {
    return _updateCallbackCRC;
}

CRC CUIControl::GetRenderCRC() {
    return _renderCallbackCRC;
}

CUIControl *CUIControl::GetParent() {
    return _pParent;  // inlined
}

short CUIControl::GetID() {
    return _ID;  // inlined
}

unsigned char CUIControl::GetVisibleFlag() {
    return _visibleFlag;  // inlined
}

float CUIControl::GetChildOffset() {
    return _childOffset;  // inlined
}

float CUIControl::GetChildXOffset() {
    return _childXOffset;  // inlined
}

bool CUIControl::GetReadOnly() {
    return _bReadOnly;  // inlined
}

bool CUIControl::GetChanged() {
    return _bChanged;  // inlined
}

unsigned char CUIControl::GetHorizAnchor() {
    return _horizAnchor;  // inlined
}

unsigned char CUIControl::GetVertAnchor() {
    return _verticalAnchor;
}

const ZeroList<CUIControl *> &CUIControl::GetChildren() {
    return _ControlList;
}

void CUIControl::InitAnimation() {}

void CUIControl::UpdateAnimation(unsigned int dt) {}

void CUIControl::SetPositionOffset(const ZeroVector3 &pos) {}

void CUIControl::SetPositionalAnimationFlag(bool flag) {}

void CUIControl::SetPositionalAnimationSpeed(unsigned int speed) {}

void CUIControl::SetColorOffset(const ZeroColor &col) {}

void CUIControl::SetColorAnimationFlag(bool flag) {}

void CUIControl::SetColorAnimationSpeed(unsigned int speed) {}

void CUIControl::MultiplyDown(ZeroMatrix &parentMatrix, CUIControl *pTargetChild, ZeroMatrix &currentMatrix) {}

const ZeroMatrix &CUIControl::GetModelToScreen() {
    return _ModelToScreen;  // inlined
}

void CUIControl::SetSelectableFlag(bool flag) {
    _bSelectable = flag;
}

bool CUIControl::GetSelectableFlag() {
    return _bSelectable;
}

void CUIControl::SetDataID(uint32_t value) {
    _dataID = value;  // inlined
}

uint32_t CUIControl::GetDataID() {
    return _dataID;  // inlined
}

void CUIControl::SetDragSelect(bool value) {
    _bDragSelect = value;  // inlined
}

bool CUIControl::GetDragSelect() {
    return _bDragSelect;  // inlined
}

CRC ReadUIName(ZeroFile *file) {
    int length = 0;
    char name[256] = {};
    file->Read32(&length, 4, 1);
    if (length < 0 || length >= static_cast<int>(sizeof name))
        return CRC("none");
    file->Read8(name, 1, length);
    return CRC(name);
}

}  // namespace fswth
