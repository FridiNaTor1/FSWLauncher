#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/HUDCircularListNode.h"
#include "fswth/hud/hud_util/HUDIcon.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

class HUDIconManager {
public:
    HUDIconManager(const HUDIconManager &) = default;
    HUDIconManager();
    ~HUDIconManager() = default;
    void Setup();
    void Cleanup();
    bool IsValid() const;
    void Submit();
    void Add(HUDIcon *);
    void Remove(HUDIcon *);
    void RemoveAllIcons();
    void Enable(bool);
    void SubmitFan(const HUD_VERTEX *pVertList, int numVerts, ZeroTexGroup *pTexGroup);
    void SubmitIcon(const HUDIcon *pIcon);
    void SubmitIconOriented(const HUDIcon *pIcon);
    void SubmitIconLabel(const HUDIcon *pIcon);
    void Clear();
    HUDIconManager &operator=(const HUDIconManager &) = default;

    HUDCircularListNode<HUDIcon> _IconList;
    bool _bEnable;
    XBCustomMaterial *_pMaterial;
    XBCustomMaterial *_pBorderMaterial;
    XBShader *_pShader;
    ZeroStateGroup *_pStateGroup;
    ZeroStateGroup *_pBorderStateGroup;
};

extern local_players::PerPlayer<HUDIconManager> g_HUDIconManager;

}  // namespace fswth
