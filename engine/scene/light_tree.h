#pragma once
// A level's static light tree (CLightTree): a kd-tree over the static geometry's primitives that
// CSceneManager::UpdateLights asks for the primitives a dynamic light reaches (CLightTree::CollectSphere: FSW PS2
// 0x30b4c0, Ten Hammers fsw/renderer/lighttree.cpp).
#include <vector>

#include "scene/scene_math.h"

namespace fsw::scene {
struct LightTree {
    struct Segment {  // CLightSegment (0x1c)
        int mesh = -1, prim = -1;  // the ZeroRenderDescriptor (Scene mesh / primitive); -1: none (never collected)
        Vec3 min, max;      // its box
    };
    struct Node {  // CLightNode (0x10)
        bool leaf = false;
        bool axisX = false;       // split on x (else z)
        float split = 0;
        int child[2] = {-1, -1};  // below / above the split
        std::vector<int> segments;  // leaf: the segments
    };
    std::vector<Segment> segments;
    std::vector<Node> nodes;  // nodes[0] = the root
};
}  // namespace fsw::scene
