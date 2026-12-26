#pragma once
// What a headset's picture leaves out because it lies beside both eyes' pictures or because the level's own walls hide it
// from both. The list of draws is made before anybody knows where the head will be when the picture is shown, so each
// picture finds this out for itself, from where its eyes are (scene/occlusion.h, once for each eye). Asked about are the
// level's meshes that never move and everything that moves within a known box; only the first can hide something. What is
// left out has no pixel.
#include "render/display_list.h"
#include "render/stereo.h"
#include "render/workers.h"
#include "scene/occlusion.h"

#include <vector>

namespace fsw::render {
class BehindWalls {
public:
    // The picture of `list` for one eye, or for both in one pass (`second`; null: only the first one). Each eye has a thread
    // of its own; the list stays as it is and the answers wait until finish().
    void start(const DisplayList& list, const stereo::Eye& first, const stereo::Eye* second);
    void finish();
    // `boxed`: MeshDrawRef::boxed or MeshPart::boxed of that list
    bool hides(uint32_t boxed) const { return boxed && boxed <= m_hidden.size() && m_hidden[boxed - 1]; }
    unsigned count() const { return m_count; }
    unsigned finer() const { return m_finer; }  // hidden from one eye by nothing but the finer rows at the horizon, the eye with more
    float took() const { return m_took; }       // ms, the slower eye
    int finerRows = 0;  // development: in every picture (1) or in none (-1), not as they are worth it

private:
    using Box = scene::OcclusionLevel::Box;
    struct Side {
        scene::OcclusionView<160, 160, 8> view;
        std::shared_ptr<const scene::OcclusionLevel> level;
        struct Near { float distance; uint32_t object; };
        std::vector<Near> near;       // the objects in the picture
        std::vector<uint32_t> order;  // `near` from front to back
        std::vector<float> nearer;    // per camera of the list: what a depth bias of 1 adds to 1 / distance, < 0: not the eye's
        std::vector<uint8_t> hidden;
        void look();
        // The job
        const DisplayList* list = nullptr;
        const std::vector<Box>* moving = nullptr;
        stereo::Eye eye;
        float took = 0;
        Worker worker;
    };
    Side m_sides[2];
    Side* m_asked[2]{};
    std::vector<Box> m_moving;
    std::vector<uint8_t> m_hidden;
    unsigned m_count = 0, m_finer = 0;
    float m_took = 0;
};
}  // namespace fsw::render
