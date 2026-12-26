#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector2.h"

namespace fswth {

class CFrame {
public:
    CFrame(const CFrame &) = default;
    CFrame();
    virtual ~CFrame();
    virtual void Render(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix);
    virtual void Update(float fElapsedTime);
    virtual void HandleKeyEvent(InputKeyEvent &Event);
    void SetPositionAtUpperLeft(bool bPosAtUpperLeft);
    void SetAbsolutePosition(const ZeroVector2 &vAbsPos);
    void SetAbsoluteSize(const ZeroVector2 &vAbsSize);
    void SetAbsoluteXPos(float fAbsXPos);
    void SetAbsoluteYPos(float fAbsYPos);
    void SetAbsoluteXSize(float fAbsXSize);
    void SetAbsoluteYSize(float fAbsYSize);
    void SetRelativePosition(const ZeroVector2 &vRelPos);
    void SetRelativeSize(const ZeroVector2 &vRelSize);
    void SetRelativeXPos(float fRelXPos);
    void SetRelativeYPos(float fRelYPos);
    void SetRelativeXSize(float fRelXSize);
    void SetRelativeYSize(float fRelYSize);
    void SetBorderColor(const ZeroColor &borderColor);
    void SetBackgroundTopColor(const ZeroColor &backgroundTopColor);
    void SetBackgroundBottomColor(const ZeroColor &backgroundBottomColor);
    virtual ZeroVector2 GetCenter();
    virtual float GetWidth();
    virtual float GetHeight();
    float GetScreenHeight();
    float GetScreenWidth();
    float GetScreenAspectRatio();
    float ConvertAbsXToScreen(float fXValue);
    float ConvertAbsYToScreen(float fYValue);
    ZeroVector2 ConvertAbsToScreen(const ZeroVector2 &vAbsPosition);
    float ConvertRelXToScreen(float fXValue);
    float ConvertRelYToScreen(float fYValue);
    ZeroVector2 ConvertRelToScreen(const ZeroVector2 &vRelPosition);
    void RenderRectangle(ZeroCamera *pCamera, const ZeroMatrix &mTransform, float fWidth, float fHeight,
            const ZeroColor &upperColor, const ZeroColor &lowerColor);
    void RenderLine(ZeroCamera *pCamera, const ZeroVector3 &vStart, const ZeroVector3 &vEnd, const ZeroColor &color);
    CFrame &operator=(const CFrame &) = default;

    ZeroMaterial *_pMaterial;
    ZeroColor _borderColor;
    ZeroColor _backgroundTopColor;
    ZeroColor _backgroundBottomColor;
    int _iSelectionIndex;
    ZeroVector2 _vPosition;
    ZeroVector2 _vSize;
    bool _bPosAtUpperLeft;
};

}  // namespace fswth
