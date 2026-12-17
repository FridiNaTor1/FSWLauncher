#include "scene/light_manager.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace fsw::scene {

namespace {
Vec3 Clamp01(const Vec3& c) {
    auto f = [](float v) { return std::min(std::max(v, 0.0f), 1.0f); };
    return {f(c.x), f(c.y), f(c.z)};
}
}  // namespace

void Light::SetDirectional(const Vec3& dir, const Vec3& col) {
    type = 1;
    flags = 0;
    direction = Normalize(dir);  // RSQRT of the length squared
    colour = Clamp01(col);
}

void Light::SetOmni(const Vec3& pos, const Vec3& col, float a0, float a1, float a2) {
    type = 2;
    flags = 0;
    position = pos;
    colour = Clamp01(col);
    c0 = a0;
    c1 = a1;
    c2 = a2;
}

void Light::SetColor(const Vec3& col) { colour = Clamp01(col); }

void LightManager::Select(Light* l) {
    if (!l || (l->flags & 2)) return;
    if (l->type == 1) {
        if (m_selDir > 3) return;
        l->flags |= 2;
        m_dir[m_selDir++] = l;
    } else {
        if (m_selPoint > 3) return;
        l->flags |= 2;
        m_point[m_selPoint++] = l;
    }
    flags |= kChanged;
}

void LightManager::DeselectAll() {
    for (int i = 0; i < m_selDir; ++i) m_dir[i]->flags &= ~2u;
    for (int i = 0; i < m_selPoint; ++i) m_point[i]->flags &= ~2u;
    m_selDir = m_selPoint = 0;
    flags |= kChanged;
}

void LightManager::Choose(const Vec3& position) {
    const uint32_t f = flags;
    if ((f & kUnlit) || !(f & 3)) return;
    flags = (f & ~3u) | kDirty;
    if (f & kManual) {
        m_dirCount = m_selDir;
        m_pointCount = m_selPoint;
        return;
    }
    const bool excludeFlag4 = (flags & 8) != 0;
    int n = m_selDir;
    for (Light* l : directional) {
        if (n == 4) break;
        if (!l || (l->flags & 0x80000003u) || (excludeFlag4 && (l->flags & 4))) continue;
        m_dir[n++] = l;
    }
    m_dirCount = n;
    // the nearest omni lights by their attenuation at `position`, below 10, after the selected ones
    float att[4] = {0, 0, 0, 0};
    int np = m_selPoint;
    for (Light* l : omni) {
        if (!l) break;
        if ((l->flags & 0x80000003u) || (excludeFlag4 && (l->flags & 4))) continue;
        const Vec3 d = position - l->position;
        const float d2 = Dot(d, d);
        const float a = l->c0 + l->c1 * std::sqrt(d2) + l->c2 * d2;
        if (np < 4) {
            if (!(a < 10.0f)) continue;
            int i = np;
            while (i > m_selPoint && a <= att[i - 1]) {
                m_point[i] = m_point[i - 1];
                att[i] = att[i - 1];
                --i;
            }
            m_point[i] = l;
            att[i] = a;
            ++np;
        } else if (a < att[3]) {
            int i = 3;
            while (i > m_selPoint && a <= att[i - 1]) {
                m_point[i] = m_point[i - 1];
                att[i] = att[i - 1];
                --i;
            }
            m_point[i] = l;
            att[i] = a;
        }
    }
    m_pointCount = np;
}

void LightManager::Upload(const Mat4& world, LightRows* r) {
    if (!(flags & kDirty)) return;
    flags &= ~kDirty;
    if (flags & kUnlit) {
        r->unlit = true;
        return;
    }
    r->unlit = false;
    r->ambient = ambient;
    for (int i = 0; i < 4; ++i) {
        const Light* d = i < m_dirCount ? m_dir[i] : nullptr;
        const Light* p = i < m_pointCount ? m_point[i] : nullptr;
        const Vec3 dc = d ? d->colour : Vec3{}, pc = p ? p->colour : Vec3{};
        r->dirColour[i][0] = dc.x, r->dirColour[i][1] = dc.y, r->dirColour[i][2] = dc.z;
        r->pointColour[i][0] = pc.x, r->pointColour[i][1] = pc.y, r->pointColour[i][2] = pc.z;
        r->c0[i] = r->c1[i] = r->c2[i] = 0;
        r->dirX[i] = r->dirY[i] = r->dirZ[i] = 0;
        r->pointX[i] = r->pointY[i] = r->pointZ[i] = 0;
    }
    for (int i = 0; i < m_pointCount; ++i)
        if (m_point[i]) r->c0[i] = m_point[i]->c0, r->c1[i] = m_point[i]->c1, r->c2[i] = m_point[i]->c2;
    r->dirCount = m_dirCount;
    r->pointCount = m_pointCount;

    Mat4 inv;
    Inverse(world, &inv);
    for (int i = 0; i < m_dirCount; ++i) {
        if (!m_dir[i]) continue;
        const Vec3 d = Normalize(TransformVector(m_dir[i]->direction * -1.0f, inv));
        r->dirX[i] = d.x, r->dirY[i] = d.y, r->dirZ[i] = d.z;
    }
    for (int i = 0; i < m_pointCount; ++i) {
        if (!m_point[i]) continue;
        const Vec3 p = TransformPoint(m_point[i]->position, inv);
        r->pointX[i] = p.x, r->pointY[i] = p.y, r->pointZ[i] = p.z;
    }
}

}  // namespace fsw::scene
