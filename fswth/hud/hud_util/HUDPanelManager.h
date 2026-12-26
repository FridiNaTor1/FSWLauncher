#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/HUDCircularListNode.h"
#include "fswth/hud/hud_util/HUDPanel.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

class HUDPanelManager {
public:
    HUDPanelManager(const HUDPanelManager &) = default;
    HUDPanelManager();
    ~HUDPanelManager();
    void Setup();
    void Cleanup();
    bool IsValid() const;
    void Update(float dt);
    void Submit();
    void AddPanel(HUDPanel *pPanel);
    void RemovePanel(HUDPanel *);
    void RemoveAllPanels();
    HUDCircularListNode<HUDPanel> *GetBucket(HUDPanelType Type);
    void SubmitBucket(HUDCircularListNode<HUDPanel> *_pBucket);
    void SubmitBucketReverseZ(HUDCircularListNode<HUDPanel> *_pBucket);
    void SubmitPanel(HUDPanel *pPanel, ZeroColor);
    void Clear();
    HUDPanelManager &operator=(const HUDPanelManager &) = default;

    XBCustomMaterial *_pMaterial;
    XBShader *_pShader3D;
    ZeroStateGroup *_pStateGroup3DWithZ;
    ZeroStateGroup *_pStateGroup3DNoZ;
    ZeroStateGroup *_pStateGroup3DReverseZ;
    HUDCircularListNode<HUDPanel> _Bucket[4];
};

extern local_players::PerPlayer<HUDPanelManager> g_HUDPanelManager;

}  // namespace fswth
