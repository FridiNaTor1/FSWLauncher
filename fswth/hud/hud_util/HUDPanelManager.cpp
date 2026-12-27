#include "fswth/hud/hud_util/HUDPanelManager.h"

#include "fswth/hud/hud_util/HUDCircularListNode.h"
#include "fswth/libraries/graphic/graphicxb/XBDrawState.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

[[maybe_unused]] static ZeroRenderState s_RenderStates3DWithZ[5] = {ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static ZeroRenderState s_RenderStates3DNoZ[6] = {ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ZFUNC, 519),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static ZeroRenderState s_RenderStates3DReverseZ[6] = {ZeroRenderState(ZERO_RENDERSTATE_CULLMODE,
        0), ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ZFUNC, 516),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static ZeroTextureStage s_SurfaceStages3D[14] = {ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_TEXCOORDINDEX, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroRenderDescriptor *s_lpStaticDesc;
local_players::PerPlayer<HUDPanelManager> g_HUDPanelManager;

static const char *const MATERAIL_NAME = "HUDPanelManagerMaterial";

void HUDPanelManager::Setup() {
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    _pMaterial = static_cast<XBCustomMaterial *>(
            pVideo->CreateMaterial(ZeroMaterialDesc(CRC(MATERAIL_NAME), AttribData(0x1208u), 0, nullptr, 0)));
    _pShader3D = XBShaderFactory::Get().FindShader(9, 0xf);
    _pStateGroup3DWithZ = ZeroStateGroup::Create(0xf0, s_RenderStates3DWithZ, s_SurfaceStages3D, nullptr, nullptr, nullptr);
    _pStateGroup3DNoZ = ZeroStateGroup::Create(0xf0, s_RenderStates3DNoZ, s_SurfaceStages3D, nullptr, nullptr, nullptr);
    _pStateGroup3DReverseZ =
            ZeroStateGroup::Create(0xf0, s_RenderStates3DReverseZ, s_SurfaceStages3D, nullptr, nullptr, nullptr);
    if (!s_lpStaticDesc) {
        s_lpStaticDesc = new ZeroRenderDescriptor;
        s_lpStaticDesc->primitive = ZERO_PRIMITIVE_TRIANGLEFAN;
        s_lpStaticDesc->format = 0x1000110;
        s_lpStaticDesc->_Codec = 0x50001;
        s_lpStaticDesc->vertexCount = 4;
    }
}

void HUDPanelManager::Cleanup() {
    RemoveAllPanels();
    _pStateGroup3DWithZ = nullptr;
    _pStateGroup3DNoZ = nullptr;
    _pStateGroup3DReverseZ = nullptr;
    _pShader3D = nullptr;
    if (_pMaterial)
        _pMaterial->Release();
    _pMaterial = nullptr;
    delete s_lpStaticDesc;
    s_lpStaticDesc = nullptr;
}

void HUDPanelManager::Submit() {
    if (!IsValid())
        return;
    _pMaterial->_ShaderGroup.setShader(_pShader3D, GFXMODE_NORMAL, 0);
    _pMaterial->SetStateGroup(_pStateGroup3DWithZ);
    SubmitBucket(&_Bucket[HUD_PANEL_TYPE_3D]);
    SubmitBucket(&_Bucket[HUD_PANEL_TYPE_3D_TWO_TONE]);
    _pMaterial->SetStateGroup(_pStateGroup3DReverseZ);
    SubmitBucketReverseZ(&_Bucket[HUD_PANEL_TYPE_3D_TWO_TONE]);
    _pMaterial->SetStateGroup(_pStateGroup3DNoZ);
    SubmitBucket(&_Bucket[HUD_PANEL_TYPE_3D_NO_Z]);
}

void HUDPanelManager::AddPanel(HUDPanel *pPanel) {
    if (pPanel->_Type > HUD_PANEL_TYPE_NONE && pPanel->_Type < HUD_PANEL_TYPE_COUNT)
        pPanel->_ListNode.LinkBefore(&_Bucket[pPanel->_Type]);
}

void HUDPanelManager::RemoveAllPanels() {
    for (auto &bucket : _Bucket)
        bucket.UnlinkAll();
}

HUDCircularListNode<HUDPanel> *HUDPanelManager::GetBucket(HUDPanelType Type) {
    return &_Bucket[Type > HUD_PANEL_TYPE_NONE && Type < HUD_PANEL_TYPE_COUNT ? Type : 0];
}

void HUDPanelManager::SubmitBucket(HUDCircularListNode<HUDPanel> *_pBucket) {
    for (auto *pNode = _pBucket->GetNext(); pNode != _pBucket; pNode = pNode->GetNext()) {
        HUDPanel *pPanel = pNode->GetObject();
        if (pPanel && pPanel->_pTexGroup && pPanel->_Color.a)
            SubmitPanel(pPanel, pPanel->_Color);
    }
}

void HUDPanelManager::SubmitBucketReverseZ(HUDCircularListNode<HUDPanel> *_pBucket) {
    for (auto *pNode = _pBucket->GetNext(); pNode != _pBucket; pNode = pNode->GetNext()) {
        HUDPanel *pPanel = pNode->GetObject();
        if (pPanel && pPanel->_pTexGroup && pPanel->_OccludedColor.a)
            SubmitPanel(pPanel, pPanel->_OccludedColor);
    }
}

void HUDPanelManager::SubmitPanel(HUDPanel *pPanel, ZeroColor Color) {
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    _pMaterial->SetTexGroup(pPanel->_pTexGroup);
    pVideo->SetMatrices(&pPanel->_Mat, 1);
    ZeroVertexRecord rec;
    s_lpStaticDesc->Lock(1, rec);
    rec.AddVertexPos(0.0f, -1.0f, -1.0f);
    rec.AddVertexPos(0.0f, 1.0f, -1.0f);
    rec.AddVertexPos(0.0f, 1.0f, 1.0f);
    rec.AddVertexPos(0.0f, -1.0f, 1.0f);
    for (int i = 0; i < 4; i++)
        rec.AddVertexColor(Color);
    rec.AddVertexUVPreCompressed(0, 0x7ff);
    rec.AddVertexUVPreCompressed(0, 0);
    rec.AddVertexUVPreCompressed(0x7ff, 0);
    rec.AddVertexUVPreCompressed(0x7ff, 0x7ff);
    s_lpStaticDesc->Unlock();
    XBDrawState &state = XBVideo::GetVideo()->GetDrawState();
    if (pPanel->_bAim)
        state.SetHeld(fsw::gpu::Held::Aim);
    pVideo->Render(*s_lpStaticDesc, _pMaterial);
    state.SetHeld(fsw::gpu::Held::None);
}

void HUDPanelManager::Clear() {
    _pMaterial = nullptr;
    _pShader3D = nullptr;
    _pStateGroup3DWithZ = nullptr;
    _pStateGroup3DNoZ = nullptr;
    _pStateGroup3DReverseZ = nullptr;
}

bool HUDPanelManager::IsValid() const {
    return _pMaterial && _pShader3D && _pStateGroup3DWithZ && _pStateGroup3DNoZ && _pStateGroup3DReverseZ;
}

void HUDPanelManager::Update(float dt) {}

void HUDPanelManager::RemovePanel(HUDPanel *pPanel) {
    pPanel->_ListNode.Unlink();
}

HUDPanelManager::HUDPanelManager() {
    Clear();
}

HUDPanelManager::~HUDPanelManager() {
    RemoveAllPanels();
}

}  // namespace fswth
