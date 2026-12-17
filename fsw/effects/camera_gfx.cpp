#include "effects/camera_gfx.h"

#include <cmath>

#include "game/camera.h"
#include "game/players.h"
#include "main/level.h"
#include "managers/random_manager.h"
#include "mmi/trig.h"
#include "render/draw2d.h"
#include "zero/zero_time.h"

namespace fsw::effects {

using scene::Vec3;

namespace {
constexpr float kCameraGFXDist = 4.0f;        // g_CameraGFXDist gp-0x6a28
constexpr float kBloodWidth = 192.0f;         // g_BloodWidth gp-0x6a24
constexpr float kBloodHeight = 144.0f;        // g_BloodHeight gp-0x6a20
constexpr float kCameraBloodDuration = 2.0f;  // g_CameraBloodDuration gp-0x6a30
constexpr float kFadeStart = 0.12f;           // gp-0x6a34
constexpr float kAlpha = 220.0f;              // gp-0x6a2c
}  // namespace

CCameraGFX* CCameraGFX::Get() {
    static CCameraGFX s_gfx[2];
    return &s_gfx[coop::Index()];
}

void CCameraGFX::AddBloodToViews(const Vec3& pos, Stain stain) {
    coop::ForEachView([&] { Get()->AddBlood(game::CCameraManager::Get()->CurrentMatrix(), pos, stain); });
}

// 0x2b52f0
void CCameraGFX::AddBlood(const scene::Mat4& camera, const Vec3& pos, Stain stain) {
    if (int(m_stains.size()) >= kMaxStains) return;
    Vec3 d = pos - camera.Translation();
    const float len = std::sqrt(scene::Dot(d, d));
    if (len > kCameraGFXDist) return;
    d = d * (1.0f / len);
    if (scene::Dot(camera.Row(0), d) < 0.7f) return;
    // ZeroVideo +0xd8 / +0xdc: the 2D space
    const float w = render::kOrthoWidth, h = render::kOrthoHeight;
    const float side = scene::Dot(camera.Row(2), d), up = scene::Dot(camera.Row(1), d);
    const float sx = 0.0f <= side ? 1.0f : -1.0f;
    const float sy = 0.0f <= up ? -1.0f : 1.0f;
    ZeroRandom& rand = *CRandomManager::Get()->GetEffectsRand();
    const float angle = (rand.GetRandFloat() * 2.0f) * 3.1415927f;
    const float cx = (rand.GetRandFloat() * w * sx + w * 0.75f) * 0.5f;
    const float cy = (rand.GetRandFloat() * h * sy + h * 0.75f) * 0.5f;
    const float size = rand.GetRandFloat() * 0.8f + 0.4f;
    // the rotation (VU0 0xd88: x the sine, y the cosine) times ScaleMatrix 0x2b5238; ZeroMatrix::RotateVector: v * M
    float s, c;
    MMI::Vu0SinCos(angle, &s, &c);
    const float sw = kBloodWidth * (size + std::fabs(side) * 1.5f);
    const float sh = kBloodHeight * (size + std::fabs(up) * 1.5f);
    BloodDesc b;
    constexpr float corners[4][2] = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
    for (int i = 0; i < 4; ++i) {
        const float x = corners[i][0], y = corners[i][1];
        b.corner[i] = {cx + (x * c - y * s) * sw, cy + (x * s + y * c) * sh, 0.0f};
    }
    b.start = ZeroTime::GetTime();
    b.duration = kCameraBloodDuration;
    b.stain = stain;
    m_stains.push_back(b);
}

// 0x2b5a00 / RenderBlood 0x2b5b20
void CCameraGFX::Render(render::DisplayList* list) {
    static const char* const kTextures[2] = {"CameraBlood", "CameraDirt"};
    const float now = ZeroTime::GetTime();
    size_t kept = 0;
    for (size_t i = 0; i < m_stains.size(); ++i) {
        const BloodDesc& b = m_stains[i];
        const XBSurfaceRef* surface = XBVideoUseSurface(kTextures[b.stain & 1]);
        if (!surface) continue;
        const float t = now - b.start;
        float f = t / b.duration;
        if (f > 1.0f) continue;
        m_stains[kept++] = b;
        if (f < 0.0f || !list) continue;
        int alpha;
        if (f < kFadeStart) {
            alpha = int(kAlpha);
        } else {
            f = (f - kFadeStart) / (1.0f - kFadeStart);
            alpha = int(kAlpha * (1.0f - f * f));
        }
        float y[4];
        for (int k = 0; k < 4; ++k) y[k] = b.corner[k].y;
        const float mid = (y[0] + y[1] + y[2] + y[3]) * 0.25f;
        const float drip = t * 4.9f * t;
        for (float& v : y)
            if (mid < v) v += drip;
        const uint32_t colour = uint32_t(uint8_t(alpha)) << 24 | 0x00ffffffu;
        constexpr float uv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        Font::Vertex v[6];
        constexpr int fan[6] = {0, 1, 2, 0, 2, 3};  // the triangle fan of four
        for (int k = 0; k < 6; ++k) {
            const int n = fan[k];
            v[k] = {b.corner[n].x, y[n], colour, uv[n][0], uv[n][1]};
        }
        render::Material2D m = surface->material;
        m.space = render::Space2D::Ortho;
        m.blend.enable = true;
        render::DrawTriangles2D(*list, m, v, 6);
    }
    m_stains.resize(kept);
}

}  // namespace fsw::effects
