// Every level's collision through CHavokManager: the static world, every shape and body its descriptors describe, and
// the ragdoll, which falls on the ground and comes to rest in one piece. Needs the installed game (FSW_TEST_TH_INSTALL).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "fswth/import/wld.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/objects/havok/CRagdollSkeleton.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokMOPP.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/as_original.h"
#include "fswth/tests/installed.h"

using namespace fswth;

static int failures;
static std::string level;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("%s: %s:%d: %s\n", level.c_str(), __FILE__, __LINE__, #x); \
            failures++; \
        } \
    } while (0)

static bool Sane(const hkVector4 &v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && v.lengthSquared3() < 1e7f;
}

static double Since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

// Euler's rule holds for a closed hull whose faces were all found
static void CheckHull(const hkConvexVerticesShape *hull) {
    std::vector<bool> used(hull->m_vertices.size());
    int corners = 0;
    for (const auto &face : hull->m_faces) {
        corners += face.count;
        for (int i = 0; i < face.count; i++)
            used[hull->m_loop[size_t(face.first + i)]] = true;
    }
    const long vertices = std::count(used.begin(), used.end(), true);
    if (vertices - corners / 2 + long(hull->m_faces.size()) != 2)
        std::printf("%s: hull of %zu corners, %zu planes: %zu faces, %d half edges, %ld corners used\n", level.c_str(),
                hull->m_vertices.size(), hull->m_planeEquations.size(), hull->m_faces.size(), corners, vertices);
    CHECK(vertices - corners / 2 + long(hull->m_faces.size()) == 2);
    hkMassProperties props;
    hkInertiaTensorComputer::computeShapeVolumeMassProperties(hull, 1, props);
    CHECK(props.m_volume > 0 && Sane(props.m_centerOfMass));
}

static void Ragdoll(CHavokManager &manager) {
    const CRagdollSkeleton &skeleton = *manager.GetRagdollSkeleton();
    if (!skeleton._pMeshDescriptor)
        return;
    CHECK(skeleton.GetRigidBodyDescriptorCount() == 11 && skeleton.GetConstraintDescriptorCount() == 10);
    const int group = manager.CreateFilterGroup();
    std::vector<CHavokBody *> bodies;
    hkShape *floor = new hkBoxShape(hkVector4(20, 1, 20), 0.01f);
    hkRigidBodyCinfo info;
    info.m_shape = floor;
    info.m_motionType = hkMotion::MOTION_FIXED;
    info.m_position = hkVector4(0, 199, 0);
    info.m_friction = 0.8f;
    info.m_collisionFilterInfo = 1;
    CHavokBody *ground = new CHavokBody(info, true);
    floor->removeReference();
    manager.AttachBody(ground, false);
    for (int i = 0; i < 11; i++) {
        ZeroHavokRBDescriptor *rb = skeleton.GetRigidBodyDescriptor(i);
        CHavokBody *body = manager.CreateRigidBody(rb, group);
        CHECK(body != nullptr);
        if (!body)
            return;
        ZeroMatrix at = rb->_worldMatrix;
        at[3].y += 201.5f;
        body->SetWorldMatrix(at);
        CHavokUtils::SetEntityFilterLayer(body, HK_LAYER_RAGDOLL);
        manager.AttachBody(body, true);
        bodies.push_back(body);
    }
    const auto Find = [&](CRC name) {
        for (int i = 0; i < 11; i++)
            if (skeleton.GetRigidBodyDescriptor(i)->_transFormCRC == name)
                return bodies[size_t(i)];
        return static_cast<CHavokBody *>(nullptr);
    };
    std::vector<hkConstraintInstance *> joints;
    for (int i = 0; i < 10; i++) {
        ZeroHavokCSDescriptor *cs = skeleton.GetConstraintDescriptor(i);
        CHavokBody *a = Find(cs->_RB1TransformCRC), *b = Find(cs->_RB2TransformCRC);
        CHECK(a && b);
        joints.push_back(manager.CreateConstraint(cs, a, b, false));
        CHECK(joints.back() != nullptr);
        manager.AttachConstraint(joints.back());
    }
    float apart = 0, before = 0;
    int asleep = -1;
    for (int n = 0; n < 15 * 121; n++) {
        manager.GetHKWorld()->stepDeltaTime(0.033f * 0.25f);
        for (int i = 0; i < 10; i++) {
            const ZeroHavokCSDescriptor *cs = skeleton.GetConstraintDescriptor(i);
            const float gap = (Find(cs->_RB1TransformCRC)->getTransform().transform(hkVector4(cs->_PositionA)) -
                    Find(cs->_RB2TransformCRC)->getTransform().transform(hkVector4(cs->_PositionB))).length3();
            apart = std::max(apart, gap);
            if (!n)
                before = std::max(before, gap);
        }
        if (asleep < 0 && !bodies[0]->isActive())
            asleep = n;
    }
    static bool once = false;
    if (!once || apart > 0.08f || asleep < 0) {
        std::printf("%s: ragdoll: joints apart %.3f (at the start %.3f), asleep after %.1f s\n", level.c_str(), apart, before,
                asleep * 0.00825);
        for (CHavokBody *body : bodies)
            std::printf("   %6.2f kg at %7.3f %7.3f %7.3f%s\n", body->getMass(), body->getPosition().x,
                    body->getPosition().y, body->getPosition().z, body->isActive() ? " awake" : "");
    }
    once = true;
    CHECK(apart < 0.08f && asleep >= 0);
    for (CHavokBody *body : bodies)
        CHECK(Sane(body->getPosition()) && body->getPosition().y > 200 && body->getPosition().y < 201);
    for (hkConstraintInstance *joint : joints) {
        manager.DetachConstraint(joint);
        manager.ReleaseConstraint(joint);
    }
    for (CHavokBody *body : bodies) {
        manager.DetachBody(body);
        manager.ReleaseRigidBody(body);
    }
    manager.DetachBody(ground);
    ground->removeReference();
}

// A mesh's tree, ours or the file's, knows all its triangles but the same ones without an area, and finds every one whose box
// is within the reach. Ours finds exactly what a look at every triangle finds, so its own form does not matter
static size_t CheckTree(const hkMoppBvTreeShape *pShape) {
    CHECK(!pShape->m_code == !AsOriginal());
    const hkMeshShape::Subpart &part = pShape->getMesh()->m_part;
    const auto corner = [&](int triangle, int c) { return hkVector4(part.m_vertexBase[part.m_indexBase[triangle * 4 + c]]); };
    std::vector<unsigned int> hits;
    pShape->queryAabb(hkAabb({-10000, -10000, -10000}, {10000, 10000, 10000}), hits);
    CHECK(std::adjacent_find(hits.begin(), hits.end()) == hits.end());
    const auto hasArea = [&](int i) {
        const hkVector4 area = (corner(i, 1) - corner(i, 0)).cross(corner(i, 2) - corner(i, 0));
        return area.dot3(area) >= 1e-7f;
    };
    for (int i = 0; i < part.m_numTriangles; i++)
        CHECK(hasArea(i) == std::binary_search(hits.begin(), hits.end(), static_cast<unsigned int>(i)));
    size_t found = 0;
    for (int i = 0; i < part.m_numTriangles; i += 1 + part.m_numTriangles / 500) {
        const hkVector4 at = corner(i, i % 3);
        const float half = 0.05f + static_cast<float>(i % 7) * 0.3f;
        pShape->queryAabb(hkAabb({at.x - half, at.y - half, at.z - half}, {at.x + half, at.y + half, at.z + half}), hits);
        CHECK(!hasArea(i) || std::binary_search(hits.begin(), hits.end(), static_cast<unsigned int>(i)));
        found += hits.size();
        // A little box beside the triangle's own, just within the reach (a level's cells are 0.0004 at most)
        for (int k = 0; k < 6 && hasArea(i); k++) {
            const float way = k & 1 ? 1.0f : -1.0f, small = 0.002f;
            hkVector4 beside = corner(i, 0);
            for (int c = 1; c < 3; c++)
                if (corner(i, c)[k / 2] * way > beside[k / 2] * way)
                    beside = corner(i, c);
            beside[k / 2] += way * (pShape->m_reach * 0.98f + small);
            hkAabb box(beside, beside);
            box.expandBy(small);
            pShape->queryAabb(box, hits);
            CHECK(std::binary_search(hits.begin(), hits.end(), static_cast<unsigned int>(i)));
        }
        if (pShape->m_code || i % 5)
            continue;
        hkAabb wide({at.x - half, at.y - half, at.z - half}, {at.x + half, at.y + half, at.z + half});
        pShape->queryAabb(wide, hits);
        wide.expandBy(pShape->m_reach);
        std::vector<unsigned int> all;
        for (int k = 0; k < part.m_numTriangles; k++) {
            hkAabb box;
            for (int c = 0; c < 3; c++)
                box.include(corner(k, c));
            const hkVector4 area = (corner(k, 1) - corner(k, 0)).cross(corner(k, 2) - corner(k, 0));
            if (box.overlaps(wide) && area.dot3(area) >= 1e-7f)
                all.push_back(static_cast<unsigned int>(k));
        }
        CHECK(all == hits);
    }
    return found;
}

int main() {
    const char *install = std::getenv("FSW_TEST_TH_INSTALL");
    if (!install) {
        std::puts("skipped: FSW_TEST_TH_INSTALL is not set");
        return 77;
    }
    if (AsOriginal() && std::filesystem::exists(std::filesystem::path(install) / "BOLT")) {
        std::puts("skipped: the files' own trees are only for comparisons with the Xbox's program, the PS2's are never read");
        return 77;
    }
    CHavokManager &manager = CHavokManager::Get();
    for (const auto &path : test::InstalledLevels(install, true)) {
        level = path.stem().string();
        const std::vector<uint8_t> file = test::ReadInstalledFile(path);
        auto pak = std::make_unique<import::WldPak>();
        std::string error;
        CHECK(pak->load(file, &error));
        UsePAK(std::move(pak));
        RegisterHKDescriptors();
        auto start = std::chrono::steady_clock::now();
        CHECK(manager.Setup());
        const double setup = Since(start);
        const bool world = manager._pStandardMOPP != nullptr;
        CHECK(world || GetPAK()->havokData().empty());
        // Every triangle of the static world but those without an area, which the files' trees don't hold either (CheckTree),
        // is hit by a ray at its middle, by itself or one in front of it
        size_t missed = 0, rays = 0;
        start = std::chrono::steady_clock::now();
        if (world) {
            const CHavokMopp &mopp = manager.GetStandardMOPP();
            for (uint32_t i = 0; i < mopp.GetTriangleCount(); i += 1 + mopp.GetTriangleCount() / 5000) {
                const unsigned short *t = mopp.GetIndices() + i * 4;
                const hkVector4 a(mopp.GetVertices()[t[0]]), b(mopp.GetVertices()[t[1]]), c(mopp.GetVertices()[t[2]]);
                hkVector4 n = (b - a).cross(c - a);
                if (!(n.dot3(n) >= 1e-7f))
                    continue;
                n.normalize3();
                const hkVector4 middle = (a + b + c) * (1.0f / 3.0f);
                const ZeroVector3 from = (middle + n * 0.5f).zero3(), to = (middle - n * 0.5f).zero3();
                rays++;
                CHavokUtils::CCastResult result(0xff);
                if (!CHavokUtils::CastRay(from, to, result, HK_LAYER_RAYCAST_STATICONLY, 0) || result._fTime > 0.501f)
                    missed++;
            }
        }
        const double cast = Since(start);
        CHECK(missed == 0);
        for (const CHavokMopp *pMopp : {manager._pStandardMOPP, manager._pGhostMOPP, manager._pCameraMOPP})
            if (pMopp)
                CheckTree(pMopp->GetShape());
        // Every body the descriptors describe
        int nBodies = 0, nHulls = 0, nShapes = 0, nNone = 0;
        std::vector<CHavokBody *> bodies;
        start = std::chrono::steady_clock::now();
        for (auto *mesh = manager._kMeshDescriptors.Minimum(); mesh; mesh = mesh->Next()) {
            for (auto *node = mesh->info->_kBodies.Minimum(); node; node = node->Next()) {
                CHavokBody *body = manager.CreateRigidBody(node->info, 0);
                if (!body) {
                    nNone++;
                    continue;
                }
                CHECK(body->isFixed() || (body->getMass() > 0 && Sane(body->m_motion.m_centerOfMassLocal) &&
                        body->m_motion.m_inertiaAndMassInv.x > 0));
                nBodies++;
                bodies.push_back(body);
            }
            for (auto *node = mesh->info->_kShapes.Minimum(); node; node = node->Next()) {
                const hkShape *shape = node->info->_pShape;
                nShapes += shape != nullptr;
                if (shape && (shape->getType() == HK_SHAPE_CONVEX_TRANSFORM || shape->getType() == HK_SHAPE_CONVEX_TRANSLATE))
                    shape = static_cast<const hkConvexTransformShape *>(shape)->m_childShape;
                if (shape && shape->getType() == HK_SHAPE_MOPP)
                    CheckTree(static_cast<const hkMoppBvTreeShape *>(shape));
                if (shape && shape->getType() == HK_SHAPE_CONVEX_VERTICES) {
                    CheckHull(static_cast<const hkConvexVerticesShape *>(shape));
                    nHulls++;
                }
            }
        }
        const double create = Since(start);
        for (CHavokBody *body : bodies)
            manager.ReleaseRigidBody(body);
        CHECK(manager._kAllBodies.GetCount() == 0);
        Ragdoll(manager);
        std::printf("%-28s world %6u triangles, set up in %5.1f ms; %zu rays %5.1f ms; %d bodies (%d none), %d shapes (%d hulls) %5.1f ms\n",
                level.c_str(), world ? manager.GetStandardMOPP().GetTriangleCount() : 0, setup, rays, cast, nBodies, nNone,
                nShapes, nHulls, create);
        manager.Cleanup();
        CHECK(!manager.GetHKWorld() && manager._kMeshDescriptors.GetCount() == 0);
    }
    std::printf("%d failures\n", failures);
    return failures != 0;
}
