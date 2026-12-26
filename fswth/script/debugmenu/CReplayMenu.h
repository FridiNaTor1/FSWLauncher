#pragma once
#include "fswth/fwd.h"
#include "fswth/script/debugmenu/CFrame.h"

namespace fswth {

class CReplayMenu : public CFrame {
public:
    CReplayMenu(const CReplayMenu &) = default;
    CReplayMenu();
    virtual ~CReplayMenu();
    virtual void Render(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) override;
    virtual void Update(float fElapsedTime) override;
    ZeroVector3 GetSliderPos(float fPercentComplete);
    float GetSliderHeight();
    void ToggleFullscreen();
    void RenderBackground(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix);
    void RenderButtons(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix);
    void RenderSlider(ZeroCamera *pCamera);
    CReplayMenu &operator=(const CReplayMenu &) = default;

    CFrame *_pTopDisplay;
    CFrame *_pBottomDisplay;
    CFrame *_pSliderBar;
    bool _bFullscreen;
};

}  // namespace fswth
