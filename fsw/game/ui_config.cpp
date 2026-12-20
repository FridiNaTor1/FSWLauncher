#include "game/ui_config.h"

#include <numbers>

#include "utility/zero_file.h"

namespace fsw::game {

namespace {
bool s_read = false;  // gp-0x51ac

// " = %d, %d, %d, %d" (R, G, B, A) to the stored ZeroColor (B, G, R, A)
bool ReadColor(ZeroFile& f, const char* section, const char* token, uint32_t* out) {
    int r = 0, g = 0, b = 0, a = 0;
    if (f.ReadSectionToken(section, token, " = %d, %d, %d, %d", &r, &g, &b, &a) == 0) return false;
    *out = uint32_t(uint8_t(b)) | uint32_t(uint8_t(g)) << 8 | uint32_t(uint8_t(r)) << 16 | uint32_t(uint8_t(a)) << 24;
    return true;
}
bool ReadFloat(ZeroFile& f, const char* section, const char* token, float* out) {
    float v = 0;
    if (f.ReadSectionToken(section, token, " = %f", &v) == 0) return false;
    *out = v;
    return true;
}
bool ReadInt(ZeroFile& f, const char* section, const char* token, int* out) {
    int v = 0;
    if (f.ReadSectionToken(section, token, " = %d", &v) == 0) return false;
    *out = v;
    return true;
}
bool ReadBool(ZeroFile& f, const char* section, const char* token, bool* out) {
    int v = 0;
    if (f.ReadSectionToken(section, token, " = %d", &v) == 0) return false;
    *out = v != 0;
    return true;
}
}  // namespace

UIConfig* UIConfig::Get() {
    static UIConfig s_config;
    return &s_config;
}

bool UIConfig::Read() {
    ZeroFile f("ui.ini", "rb");
    if (!f.IsOpen()) return false;
    const char* c = "[Cursor]";
    // the first chain: a value not read ends the reader (the chain's floats are read straight into the statics)
    if (!ReadBool(f, c, "ShowRayhitVectors", &showRayhitVectors) || !ReadBool(f, c, "FreeRoaming", &freeRoaming) ||
        !ReadFloat(f, c, "MinHorizSpeed", &minHorizSpeed) || !ReadFloat(f, c, "HorizSpeedFactor", &horizSpeedFactor) ||
        !ReadFloat(f, c, "MinVertSpeed", &minVertSpeed) || !ReadFloat(f, c, "VertSpeedFactor", &vertSpeedFactor) ||
        !ReadFloat(f, c, "Size", &size))
        return false;
    ReadFloat(f, c, "MaxCursorDist", &maxCursorDist);
    ReadFloat(f, c, "OutOfSightDist", &outOfSightDist);
    ReadColor(f, c, "FgColor", &cursorFgColor);
    ReadColor(f, c, "BgColor", &cursorBgColor);
    ReadColor(f, c, "HitColor", &cursorHitColor);
    ReadColor(f, c, "ErrColor", &cursorErrColor);
    ReadFloat(f, c, "DeadOrInjuredRadius", &deadOrInjuredRadius);
    ReadFloat(f, c, "CursorInteractDist", &cursorInteractDist);
    ReadFloat(f, c, "MinCamDist", &minCamDist);
    ReadFloat(f, c, "CursorBoundary", &cursorBoundary);
    ReadFloat(f, c, "CursorFactor", &cursorFactor);
    ReadFloat(f, c, "CursorMaxPush", &cursorMaxPush);
    ReadFloat(f, c, "OffscreenBoundary", &offscreenBoundary);
    ReadFloat(f, c, "StickyCursorScale", &stickyCursorScale);
    ReadFloat(f, c, "CursorWidth", &cursorWidth);
    ReadFloat(f, c, "CursorRotSpeed", &cursorRotSpeed);
    ReadFloat(f, c, "CursorFadeInSpeed", &cursorFadeInSpeed);
    ReadFloat(f, c, "CursorInactiveAlpha", &cursorInactiveAlpha);
    ReadFloat(f, c, "CursorFadeOutSpeed", &cursorFadeOutSpeed);
    ReadColor(f, c, "CursorMeshFgColor", &cursorMeshFgColor);
    ReadColor(f, c, "TargetYesColor", &targetYesColor);
    ReadColor(f, c, "TargetNoColor", &targetNoColor);
    ReadColor(f, c, "ExitYesColor", &exitYesColor);
    ReadColor(f, c, "ExitNoColor", &exitNoColor);
    ReadColor(f, c, "CursorMeshBgColor", &cursorMeshBgColor);
    ReadFloat(f, c, "CursorTrailDecay", &cursorTrailDecay);
    const char* a = "[Arrow]";
    if (!ReadFloat(f, a, "ArrowWidth", &arrowWidth) || !ReadFloat(f, a, "ArrowHeight", &arrowHeight) ||
        !ReadFloat(f, a, "ArrowHoverDist", &arrowHoverDist))
        return false;
    ReadFloat(f, a, "LeaveBehindWidth", &leaveBehindWidth);
    ReadFloat(f, a, "LeaveBehindHeight", &leaveBehindHeight);
    const char* l = "[LiveMarkers]";
    ReadFloat(f, l, "LiveMarkWidth", &liveMarkWidth);
    ReadFloat(f, l, "LiveMarkHeight", &liveMarkHeight);
    ReadFloat(f, l, "LiveMarkHoverDist", &liveMarkHoverDist);
    ReadColor(f, l, "LiveMarkColor", &liveMarkColor);
    ReadColor(f, l, "LiveMarkTLColor", &liveMarkTLColor);
    const char* icon = "[Icon]";
    ReadFloat(f, icon, "MeshIconSize", &meshIconSize);
    ReadFloat(f, icon, "MeshIconFadeSpeed", &meshIconFadeSpeed);
    scene::Vec3 position, angles;
    if (f.ReadSectionToken(icon, "MeshIconPos", " = %f, %f, %f", &position.x, &position.y, &position.z) == 3)
        meshIconPos = position;
    if (f.ReadSectionToken(icon, "MeshIconAngles", " = %f, %f, %f", &angles.x, &angles.y, &angles.z) == 3)
        meshIconAngles = angles * (std::numbers::pi_v<float> / 180.0f);
    // [Targeting]'s two chains gate the rest of the
    // reader (their values: with the target cursor), [RoleIndicators] comes after them.
    const char* t = "[Targeting]";
    float v = 0;
    uint32_t col = 0;
    if (!ReadFloat(f, t, "TargetWidth", &v) || !ReadFloat(f, t, "TargetHeight", &v) ||
        !ReadFloat(f, t, "MinTargetSize", &v) || !ReadColor(f, t, "TargetOutlineCol", &col))
        return true;
    if (!ReadFloat(f, t, "CrosshairHeight", &v) || !ReadFloat(f, t, "CrosshairSpeed", &v) ||
        !ReadColor(f, t, "CrosshairColor", &col))
        return true;
    const char* r = "[RoleIndicators]";
    ReadFloat(f, r, "RIOffset", &riOffset);
    ReadFloat(f, r, "RINameOffset", &riNameOffset);
    ReadColor(f, r, "RINameColor", &riNameColor);
    ReadInt(f, r, "RITriHeight", &riTriHeight);
    ReadInt(f, r, "RITriHalfWidth", &riTriHalfWidth);
    ReadInt(f, r, "RISeparation", &riSeparation);
    return true;
}

void UIConfig::PostLoad() {
    if (s_read) return;
    Get()->Read();
    s_read = true;
}

void UIConfig::ResetForTests() {
    *Get() = UIConfig();
    s_read = false;
}

}  // namespace fsw::game
