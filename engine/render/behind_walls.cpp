#include "render/behind_walls.h"
#include "render/frame_layout.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>

namespace fsw::render {
void BehindWalls::Side::look() {
    const auto start = std::chrono::steady_clock::now();
    if (level != list->level) view.of(level = list->level);
    const auto& objects = list->boxed();
    const auto box = [&](const BoxedObject& o) -> const Box& { return o.moves ? (*moving)[o.box] : level->boxes[o.box]; };
    hidden.assign(objects.size(), 1);
    // A bias scales the depth's part that is the same at every distance (Prepared::updateView in scene.cpp).
    nearer.clear();
    for (const ViewCamera& c : list->cameras()) {
        double p[4][4];
        for (int r = 0; r < 4; ++r)
            for (int k = 0; k < 4; ++k) p[r][k] = c.proj[r][k];
        stereo::project(p, eye, kFrameWidth, kFrameHeight);
        nearer.push_back(c.scene == stereo::anchor.scene && c.proj[2][3] == 1 && p[3][2] > 0 ? float(std::max(.15 * p[2][2] / p[3][2], 0.)) : -1);
    }
    // (a little more than the picture, so that its very edge is nobody's border case)
    const float across = (eye.right - eye.left) * .02f, down = (eye.up - eye.down) * .02f;
    view.begin(eye.view, eye.left - across, eye.right + across, eye.up + down, eye.down - down, .04f, false);
    near.clear();
    for (uint32_t i = 0; i < objects.size(); ++i) {
        const BoxedObject& o = objects[i];
        if (!o.camera || o.camera > nearer.size() || nearer[o.camera - 1u] < 0) {
            hidden[i] = 0;
            continue;
        }
        float distance;
        if (!view.inView(box(o), &distance)) continue;
        if (o.solid) view.present(o.box);
        near.push_back({distance, i});
    }
    // From front to back, by eighths of a doubling of the distance
    constexpr int kSteps = 128;
    const auto step = [](float d) { return d > .125f ? std::min(int(std::bit_cast<uint32_t>(d) >> 20) - 0x3df, kSteps - 1) : 0; };
    std::array<uint32_t, kSteps + 1> at{};
    for (const Near& n : near) ++at[size_t(step(n.distance)) + 1];
    for (size_t i = 1; i <= kSteps; ++i) at[i] += at[i - 1];
    order.resize(near.size());
    for (size_t i = 0; i < near.size(); ++i) order[at[size_t(step(near[i].distance))]++] = uint32_t(i);
    for (const uint32_t n : order) {
        const BoxedObject& o = objects[near[n].object];
        if (view.covered(box(o), std::max(float(o.bias), 0.f) * nearer[o.camera - 1u])) continue;
        hidden[near[n].object] = 0;
        if (o.solid) view.draw(o.box, near[n].distance);
    }
    took = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
}

void BehindWalls::start(const DisplayList& list, const stereo::Eye& first, const stereo::Eye* second) {
    m_asked[0] = m_asked[1] = nullptr;
    if (!list.level || list.boxed().empty()) return;
    m_moving.clear();
    for (const WorldBox& b : list.movingBoxes()) {
        Box& box = m_moving.emplace_back();
        const float* const low = b.low;
        const float* const high = b.high;
        box.centre = {(low[0] + high[0]) * .5f, (low[1] + high[1]) * .5f, (low[2] + high[2]) * .5f};
        box.axis[0].x = (high[0] - low[0]) * .5f, box.axis[1].y = (high[1] - low[1]) * .5f, box.axis[2].z = (high[2] - low[2]) * .5f;
    }
    // (a pass for each eye: the side that this eye had the last time knows which walls matter)
    m_asked[0] = &m_sides[!second && first.left + first.right > 0];
    if (second) m_asked[1] = &m_sides[1];
    for (int i = 0; i < 2; ++i) {
        Side* const side = m_asked[i];
        if (!side) continue;
        side->list = &list, side->moving = &m_moving, side->eye = i ? *second : first;
        side->view.always = finerRows;
        side->worker.start([](void* s) { static_cast<Side*>(s)->look(); }, side);
    }
}

void BehindWalls::finish() {
    m_hidden.clear();
    m_count = m_finer = 0, m_took = 0;
    for (Side* side : m_asked) {
        if (!side) continue;
        side->worker.wait();
        m_took = std::max(m_took, side->took), m_finer = std::max(m_finer, side->view.finerBoxes());
        if (m_hidden.empty()) m_hidden.swap(side->hidden);
        else for (size_t i = 0; i < m_hidden.size(); ++i) m_hidden[i] &= side->hidden[i];
    }
    m_asked[0] = m_asked[1] = nullptr;
    for (const uint8_t h : m_hidden) m_count += h;
}
}  // namespace fsw::render
