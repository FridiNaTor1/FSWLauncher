#pragma once
#include "fswth/fwd.h"
#include "fswth/script/debugmenu/CFrame.h"

namespace fswth {

class CCoreDataFrame : public CFrame {
public:
    CCoreDataFrame(const CCoreDataFrame &) = default;
    CCoreDataFrame();
    virtual ~CCoreDataFrame();
    virtual void Render(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) override;
    virtual void Update(float fElapsedTime) override;
    virtual void HandleKeyEvent(InputKeyEvent &Event) override;
    void SetCore(CCore *);
    CCore *GetCore();
    void RenderCivilianCore(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix);
    void RenderVehicleCore(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix);
    void RenderSoldierCore(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix);
    CCoreDataFrame &operator=(const CCoreDataFrame &) = default;

    CCore *_pSelectedCore;
};

}  // namespace fswth
