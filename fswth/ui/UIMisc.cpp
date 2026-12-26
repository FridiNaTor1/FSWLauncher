#include "fswth/ui/UIMisc.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "fswth/camera/CameraMisc.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"
#include "fswth/sound/CSoundEngine.h"

namespace fswth {

[[maybe_unused]] static ZeroMaterial *s_pMaterial;
CRC UI_SELECT_SOUND("Menu::hud_select");
CRC UI_CONFIRM_SOUND("Menu::hud_confirm");
CRC UI_CANCEL_SOUND("Menu::hud_cancel");
CRC UI_DENY_SOUND("Menu::hud_deny");

void DrawCompass(ZeroCamera *pCam) {
    UNPORTED("DrawCompass");  // no caller in the original
}

const char *GetHMS(int elapsedSec) {
    static char buff[32];
    std::snprintf(buff, sizeof buff, "%02d:%02d:%02d", elapsedSec / 3600, elapsedSec / 60 % 60, elapsedSec % 60);
    return buff;
}

bool DeadzoneHelper(float &Input) {
    const bool bOutside = Zero_abs(Input) > 0.5f;
    Input = CameraMisc::OutsideDeadZone(Input);
    return bOutside;
}

// A stick's round way made square. outY is a value in the original too: y stays as the stick gives it.
void SquareUpInput(float x, float y, float &outX, float outY) {
    const float x2 = x * x, y2 = y * y;
    if (x2 >= 0.0001f && y2 >= 0.0001f) {
        const float r = Zero_sqrt(y2 + x2);
        if (x2 <= y2)
            x = x / y * (y < 0.0f ? -1.0f : 1.0f) * r;
        else
            x = (x < 0.0f ? -1.0f : 1.0f) * r;
        x = std::clamp(x, -1.0f, 1.0f);
    }
    outX = x;
}

[[maybe_unused]] static ZeroMaterial *GetMaterial() {
    if (!s_pMaterial)
        s_pMaterial = ZeroVideo::GetVideo()->CreateMaterial(ZeroMaterialDesc(CRC(), AttribData(0u), 0xf0, nullptr,
                0));
    return s_pMaterial;
}

void UILineCleanup() {
    if (s_pMaterial)
        s_pMaterial->Release();
    s_pMaterial = nullptr;
}

void UILine3D(ZeroCamera *pCam, ZeroVector3 p0, ZeroVector3 p1, ZeroColor c0, ZeroColor c1) {
    ZeroRenderDescriptor desc;
    desc.primitive = ZERO_PRIMITIVE_LINESTRIP;
    desc.format = 0x10;
    desc._Codec = 0x50000;
    desc.vertexCount = 2;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    rec.AddVertexPos(p0);
    rec.AddVertexPos(p1);
    rec.AddVertexColor(c0);
    rec.AddVertexColor(c1);
    desc.Unlock();
    ZeroVideo::GetVideo()->Render(desc, GetMaterial());
}

void UICircle3D(ZeroCamera *lpCamera, ZeroVector3 center, float radius, int numSegments, ZeroColor color) {
    numSegments = std::clamp(numSegments, 3, 256);
    ZeroRenderDescriptor desc;
    desc.primitive = ZERO_PRIMITIVE_LINESTRIP;
    desc.format = 0x10;
    desc._Codec = 0x50000;
    desc.vertexCount = static_cast<uint32_t>(numSegments) + 1;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    for (int i = 0; i <= numSegments; i++) {
        const float angle = static_cast<float>(i) * (6.2831855f / static_cast<float>(numSegments));
        rec.AddVertexPos(std::sin(angle) * radius + center.x, center.y, std::cos(angle) * radius + center.z);
        rec.AddVertexColor(color);
    }
    desc.Unlock();
    ZeroVideo::GetVideo()->Render(desc, GetMaterial());
}

void UIPlaySound(CRC Name) {
    CSoundEngine::Get().Play(Name);
}

}  // namespace fswth
