#pragma once
// The lines of tools/th/leveldump.py (what the original holds after loading a level) against the port's objects and bodies
#include <cxxabi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <typeinfo>
#include <vector>

#include "fswth/libraries/physics/Shapes.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"

namespace fswth::test {

struct Line {
    std::string key;                 // object LIST NAME, or body OBJECT and which of its bodies
    std::vector<std::string> words;  // must be the same
    std::vector<float> floats;       // nearly
};

inline std::string ClassName(const char *name) {
    int status;
    char *text = abi::__cxa_demangle(name, nullptr, nullptr, &status);
    std::string s = text ? text : name;
    std::free(text);
    return s.starts_with("fswth::") ? s.substr(7) : s;
}

inline std::string Hex(uint32_t v) {
    char s[12];
    std::snprintf(s, sizeof s, "%08x", v);
    return s;
}

inline const char *ShapeName(const hkShape *shape) {
    switch (shape ? shape->getType() : 0) {
    case HK_SHAPE_SPHERE: return "hkSphereShape";
    case HK_SHAPE_BOX: return "hkBoxShape";
    case HK_SHAPE_CAPSULE: return "hkCapsuleShape";
    case HK_SHAPE_CONVEX_VERTICES: return "hkConvexVerticesShape";
    case HK_SHAPE_LIST: return "hkListShape";
    case HK_SHAPE_CONVEX_TRANSLATE: return "hkConvexTranslateShape";
    case HK_SHAPE_CONVEX_TRANSFORM: return "hkConvexTransformShape";
    case HK_SHAPE_MOPP: return "hkMoppBvTreeShape";
    case HK_SHAPE_TRANSFORM: return "hkTransformShape";
    }
    return "-";
}

inline const char *MotionName(hkMotion::MotionType type) {
    static const char *names[] = {"-", "hkBoxMotion", "hkSphereMotion", "hkStabilizedSphereMotion", "hkBoxMotion", "hkStabilizedBoxMotion",
        "hkKeyframedRigidMotion", "hkFixedRigidMotion"};
    return names[type];
}

// Men are not the level's: their ragdolls (flag 0x200) don't count
inline std::vector<Line> HereLines() {
    std::vector<Line> out;
    const auto Object = [&](const char *list, uint32_t key, const CGameObject *o) {
        const ZeroVector4 &at = o->_WorldMtx.posit___;
        out.push_back({std::string(list) + ' ' + Hex(key), {ClassName(typeid(*o).name()), Hex(o->_crcMesh.crc), std::to_string(o->_lCurrentHealth),
            std::to_string(o->_lMaxHealth), o->_pRigidBody ? "body" : "0"}, {at.x, at.y, at.z}});
    };
    const CPropManager &props = CPropManager::Get();
    for (auto *n = props._kProps.Minimum(); n; n = n->Next())
        Object("prop", n->key.crc, n->info);
    for (auto *n = props._kStaticProps.Minimum(); n; n = n->Next())
        Object("static", n->key.crc, n->info);
    for (auto *n = props._kAnimProps.Minimum(); n; n = n->Next())
        Object("anim", n->key.crc, n->info);
    for (auto *n = props._kDegradables.Minimum(); n; n = n->Next())
        out.push_back({"degradable " + Hex(n->key.crc), {"-", "0", "0", "0", "0"}, {0, 0, 0}});
    for (auto *n = props._kVehicles.Minimum(); n; n = n->Next())
        Object("vehicle", n->key.crc, n->info);
    std::vector<const CHavokBody *> bodies;
    for (auto *n = CHavokManager::Get()._kAllBodies.Minimum(); n; n = n->Next())
        if (!(n->info->_lFlags & 0x200))
            bodies.push_back(n->info);
    std::sort(bodies.begin(), bodies.end(), [](const CHavokBody *a, const CHavokBody *b) { return a->_lID < b->_lID; });
    std::map<std::string, int> count;
    for (const CHavokBody *b : bodies) {
        const hkMotion &m = b->m_motion;
        const std::string name = b->_pReference ? Hex(b->_pReference->id.crc) : "00000000";
        const hkTransform &t = m.m_transform;
        const bool box = !b->isFixedOrKeyframed();
        std::vector<float> f = {b->m_friction, b->m_restitution, m.m_inertiaAndMassInv.w, box ? m.m_inertiaAndMassInv.x : 0.0f,
            box ? m.m_inertiaAndMassInv.y : 0.0f, box ? m.m_inertiaAndMassInv.z : 0.0f, m.m_linearDamping, m.m_angularDamping,
            m.m_maxLinearVelocity, m.m_maxAngularVelocity, m.m_centerOfMass.x, m.m_centerOfMass.y, m.m_centerOfMass.z};
        for (const hkVector4 &v : {t.m_rotation.m_col0, t.m_rotation.m_col1, t.m_rotation.m_col2, t.m_translation})
            f.insert(f.end(), {v.x, v.y, v.z});
        char flags[8], filter[12];
        std::snprintf(flags, sizeof flags, "%x", b->_lFlags);
        std::snprintf(filter, sizeof filter, "%x", b->getCollidable()->m_collisionFilterInfo);
        out.push_back({"body " + name + '.' + std::to_string(count[name]++), {std::to_string(b->_lID), flags, filter, MotionName(m.m_type),
            ShapeName(b->getCollidable()->m_shape)}, f});
    }
    return out;
}

inline std::vector<Line> ThereLines(const char *path) {
    std::vector<Line> out;
    std::map<std::string, int> count;
    std::ifstream in(path);
    std::string text;
    while (std::getline(in, text)) {
        std::istringstream s(text);
        std::string kind;
        s >> kind;
        Line line;
        std::vector<std::string> w(5);
        if (kind == "object") {
            std::string list, name;
            s >> list >> w[0] >> name >> w[1] >> w[2] >> w[3] >> w[4];
            w[4] = w[4] == "0" ? "0" : "body";
            line.key = list + ' ' + name;
        } else {
            std::string name;
            s >> w[0] >> w[1] >> w[2] >> w[3] >> w[4] >> name;
            if (std::stoul(w[1], nullptr, 16) & 0x200)
                continue;
            line.key = "body " + name + '.' + std::to_string(count[name]++);
        }
        if (w[1] == "00000000" && kind == "object" && line.key.starts_with("degr"))
            w[1] = "0";
        line.words = w;
        for (float f; s >> f;)
            line.floats.push_back(f);
        out.push_back(line);
    }
    return out;
}

// How many lines differ; `shown` of each kind are printed. Floats may be `near` apart, or that part of their size
inline int CompareLevel(const char *path, float near, int shown) {
    static const char *kObject[] = {"class", "mesh", "health", "most health", "has a body", "place"};
    static const char *kBody[] = {"number", "flags", "filter", "motion", "shape", "friction", "restitution", "mass", "inertia", "damping", "limits",
        "mass centre", "axes", "place"};
    static const int kPart[] = {5, 6, 7, 8, 8, 8, 9, 9, 10, 10, 11, 11, 11, 12, 12, 12, 12, 12, 12, 12, 12, 12, 13, 13, 13};
    std::map<std::string, Line> here;
    const std::vector<Line> mine = HereLines(), there = ThereLines(path);
    for (const Line &line : mine)
        here[line.key] = line;
    std::map<std::string, int> kinds;
    std::map<std::string, float> most;
    int wrong = 0;
    const auto Print = [&](const std::string &kind, const std::string &text) {
        if (kinds[kind]++ < shown)
            std::printf("  %s: %s\n", kind.c_str(), text.c_str());
    };
    for (const Line &line : there) {
        const auto it = here.find(line.key);
        if (it == here.end()) {
            wrong++;
            Print("only there", line.key + ' ' + line.words[0] + ' ' + line.words[3] + ' ' + line.words[4]);
            continue;
        }
        const Line &own = it->second;
        const bool body = line.key.starts_with("body");
        bool same = true;
        for (size_t i = 0; i < 5; i++)
            if (line.words[i] != own.words[i]) {
                same = same && body && !i;  // the numbers of the bodies are only counted
                Print(std::string(body ? "body: " : "object: ") + (body ? kBody : kObject)[i], line.key + " there " + line.words[i] + " here " + own.words[i]);
            }
        std::string last;
        for (size_t i = 0; i < line.floats.size() && i < own.floats.size(); i++) {
            const float a = line.floats[i], b = own.floats[i], d = std::fabs(a - b);
            const std::string part = body ? std::string("body: ") + kBody[kPart[i]] : "object: place";
            most[part] = std::max(most[part], d);
            if (d <= near * std::max(1.0f, std::fabs(a) * 0.01f) || part == last)
                continue;
            last = part;
            same = false;
            Print(part, line.key + ' ' + line.words[3] + ' ' + line.words[4] + " there " + std::to_string(a) + " here " + std::to_string(b));
        }
        wrong += !same;
        here.erase(it);
    }
    for (const auto &[key, line] : here) {
        wrong++;
        Print("only here", key + ' ' + line.words[0] + ' ' + line.words[3] + ' ' + line.words[4]);
    }
    std::printf("%zu lines there, %zu here, %d differ\n", there.size(), mine.size(), wrong);
    for (const auto &[kind, n] : kinds)
        std::printf("  %-22s %d\n", kind.c_str(), n);
    for (const auto &[part, d] : most)
        if (d > 0)
            std::printf("  farthest %-22s %g\n", part.c_str(), double(d));
    return wrong;
}

}  // namespace fswth::test
