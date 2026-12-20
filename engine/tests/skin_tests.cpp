// Skinned meshes and animation, the pure parts: Trig_Asin / Trig_Acos / Vu0_SinCos, the PS2SkinMesh skinning loop on a
// synthetic record, the animation tracks (CAnimTrack::GetRotation / GetPosition), Interpolate, CAnimObject::Update's
// bone matrix, the base-layer pose (CSoldier::Tick), s_LODBones, and the ZeroSkinMesh bones / matrices
// (Scene::BindSkin, ZeroBaseNode::Find, ZeroSkinMesh::Render).
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <tuple>
#include <vector>

#include "import/ps2/mesh_records.h"
#include "import/ps2/shadow_records.h"
#include "interface/crc.h"
#include "reference/skin.h"
#include "mmi/trig.h"
#include "scene/anim.h"
#include "scene/mesh_data.h"
#include "scene/mesh_shading.h"
#include "scene/scene.h"
#include "scene/shadow_volume.h"

using namespace fsw::scene;

static int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)
static bool near(float a, float b, float e) { return std::fabs(a - b) <= e; }

static void Trig() {
    // the four-term arcsine series is the original's: its error peaks at the 0.70710677 switch (8.2e-4)
    for (int i = -100; i <= 100; ++i) {
        const float x = float(i) / 100.0f;
        CHECK(near(MMI::TrigAcos(x), std::acos(x), 1e-3f));
        CHECK(near(MMI::TrigAsin(x), std::asin(x), 1e-3f));
    }
    CHECK(near(MMI::TrigAsin(0.5f), std::asin(0.5f), 2e-5f) && near(MMI::TrigAcos(1.0f), 0.0f, 1e-6f));
    for (int i = -40; i <= 40; ++i) {
        const float a = float(i) * 0.25f;
        float s, c;
        MMI::Vu0SinCos(a, &s, &c);
        CHECK(near(s, std::sin(a), 1e-4f));
        CHECK(near(c, std::cos(a), 1e-4f));
    }
}

static void Put32(std::vector<uint8_t>& b, size_t at, uint32_t v) { std::memcpy(b.data() + at, &v, 4); }
static float Get32f(const std::vector<uint8_t>& b, size_t at) {
    float v;
    std::memcpy(&v, b.data() + at, 4);
    return v;
}
static uint32_t Get32(const std::vector<uint8_t>& b, size_t at) {
    uint32_t v;
    std::memcpy(&v, b.data() + at, 4);
    return v;
}
static uint16_t Get16(const std::vector<uint8_t>& b, size_t at) {
    uint16_t v;
    std::memcpy(&v, b.data() + at, 2);
    return v;
}

static void Skin() {
    // three vertex qwords: v0 (1, 2, 3) normal +z (fields 15, 15, 31), slot 5; v1 (4, 5, 6) normal +x, weight 0x80 (0.5)
    // with the strip-restart bit; then one qword of batch data (the REF target: the batch's colour, UNPACK V4-8 USN
    // FLG -> 5, and MSCAL)
    std::vector<uint8_t> v(48, 0);
    const float p0[3] = {1, 2, 3}, p1[3] = {4, 5, 6};
    std::memcpy(v.data(), p0, 12);
    Put32(v, 12, 15u | 15u << 5 | 31u << 10 | 5u << 24);
    std::memcpy(v.data() + 16, p1, 12);
    Put32(v, 28, 31u | 15u << 5 | 15u << 10 | 0x8000u | 0x80u << 16);
    Put32(v, 32, 0x6e01c005u), Put32(v, 36, 0x80808080u), Put32(v, 40, 0x14000000u);
    // commands: start a packet of 3 vertices (qwc 4, header 0x01010302: float positions, 3 vertices, one colour, culled), load A = matrix 1 and B = matrix 0
    // (identity), v0 with A storing its slot, v1 with A / B blended, the cached slot 5 again with ADC, finish (REF 1 qword at +0), end
    const uint8_t cmds[] = {0x00, 0x43, 4, 0x02, 0x03, 0x01, 0x01, 0x2c, 1, 0, 0x44, 0x0c, 0xc5, 0x00, 0x81, 0, 0, 0x00, 0x00};
    float mats[2][16] = {};
    for (auto& m : mats) m[0] = m[5] = m[10] = m[15] = 1.0f;
    mats[1][0] = mats[1][5] = mats[1][10] = 2.0f;
    mats[1][12] = 10, mats[1][13] = 20, mats[1][14] = 30;
    MMI::SkinOutput so;
    const uint64_t codes = uint64_t(0x14000000u) | uint64_t(0x01000104u) << 32;
    CHECK(MMI::PS2SkinMesh(v.data(), v.size(), cmds, sizeof cmds, mats, 2, codes, &so));
    CHECK(so.error.empty());
    CHECK(so.vertices == 2 && so.cached == 1 && so.batches == 1);
    CHECK(so.packets.size() == 2);
    if (so.packets.size() != 2) return;
    const std::vector<uint8_t>& pk = so.packets[0];
    CHECK(pk.size() == 16 + 4 * 16);
    CHECK(Get32(pk, 0) == 0x10000004u && Get32(pk, 8) == 0x14000000u && Get32(pk, 12) == 0x01000104u);
    CHECK(Get32(pk, 16) == 0x6e018000u && Get32(pk, 20) == 0x01010302u && Get32(pk, 24) == 0x68038003u);
    // v0: 2 p + (10, 20, 30); v1: (2 p + T + p) / 2; the cached copy of v0
    CHECK(Get32f(pk, 28) == 12.0f && Get32f(pk, 32) == 24.0f && Get32f(pk, 36) == 36.0f);
    CHECK(Get32f(pk, 40) == 11.0f && Get32f(pk, 44) == 17.5f && Get32f(pk, 48) == 24.0f);
    CHECK(Get32f(pk, 52) == 12.0f && Get32f(pk, 56) == 24.0f && Get32f(pk, 60) == 36.0f);
    CHECK(Get32(pk, 64) == 0x6f038004u);
    // normals renormalised to 120 and packed: +z -> (15, 15, 30); +x -> (30, 15, 15) with its bit 15 kept; the cached
    // one with ADC from the command's bit 6
    CHECK(Get16(pk, 68) == (15 | 15 << 5 | 30 << 10));
    CHECK(Get16(pk, 70) == (30 | 15 << 5 | 15 << 10 | 0x8000));
    CHECK(Get16(pk, 72) == (15 | 15 << 5 | 30 << 10 | 0x8000));
    CHECK(Get16(pk, 74) == 0 && Get32(pk, 76) == 0);  // padded to the qword
    const std::vector<uint8_t>& ref = so.packets[1];
    CHECK(ref.size() == 32 && Get32(ref, 0) == 0x30000001u && Get32(ref, 16) == 0x6e01c005u);
    // the load-time import of the same record (import/ps2/mesh_records.h): bind-space vertices with their bone
    // indices and weights, skinned at draw time; skinning them gives the reference's positions and normals
    MeshGeometry geo;
    MeshColours col;
    std::string err;
    CHECK(fsw::import::ps2::DecodeSkinnedRecord(v.data(), v.size(), cmds, sizeof cmds, &geo, &col, &err));
    if (!err.empty()) std::fprintf(stderr, "skin import: %s\n", err.c_str());
    CHECK(col.rgba.size() == 3 && col.rgba[0] == 0x80808080u);
    CHECK(geo.skinned && geo.vertices.size() == 3 && col.rgba.size() == 3);
    CHECK(geo.indices.empty());  // the one triangle ends on the cached copy, whose ADC bit drops it
    if (geo.vertices.size() == 3) {
        const float want[3][3] = {{12, 24, 36}, {11, 17.5f, 24}, {12, 24, 36}};
        const uint32_t bones[3] = {1, 2, 1};
        for (int i = 0; i < 3; ++i) {
            const fsw::render::MeshVertex& mv = geo.vertices[size_t(i)];
            CHECK((mv.flags >> 8 & 3) == bones[i]);
            float pos[3], nrm[3], q[3];
            SkinVertex(mv, mats, pos, nrm);
            QuantiseSkinnedNormal(nrm, q);
            CHECK(pos[0] == want[i][0] && pos[1] == want[i][1] && pos[2] == want[i][2]);
            // the packed normal fields of the reference packet (field * 8 / 124 - 1)
            const uint16_t f = Get16(pk, 68 + size_t(i) * 2);
            for (int k = 0; k < 3; ++k) CHECK(near(q[k], float((f >> (5 * k) & 31) << 3) * 0.00806452f - 1.0f, 1e-6f));
        }
        CHECK(geo.vertices[1].weights[0] == 0.5f);
        auto three = geo.vertices[0];
        three.flags = 3 << 8;
        three.bones[0] = 1;
        three.bones[1] = three.bones[2] = 0;
        three.weights[0] = 0.25f;
        three.weights[1] = 0.5f;
        float pos[3], normal[3];
        SkinVertex(three, mats, pos, normal);
        for (int k = 0; k < 3; ++k) {
            CHECK(pos[k] == 0.25f * want[0][k] + 0.75f * p0[k]);
            CHECK(normal[k] == (three.normal[k] * 0.5f + three.normal[k] * 0.5f) + three.normal[k] * 0.25f);
        }
    }
    // a vertex blending with a matrix register the record never loaded: refused (its value would be another mesh's)
    const uint8_t unloaded[] = {0x00, 0x43, 4, 0x02, 0x03, 0x01, 0x01, 0x24, 1, 0x44, 0x0c, 0xc5, 0x00, 0x81, 0, 0, 0x00, 0x00};
    MeshGeometry geo2;
    MeshColours col2;
    CHECK(!fsw::import::ps2::DecodeSkinnedRecord(v.data(), v.size(), unloaded, sizeof unloaded, &geo2, &col2, &err));
    // errors: a matrix index past the bone matrices, a vertex outside a packet
    CHECK(!MMI::PS2SkinMesh(v.data(), v.size(), cmds, sizeof cmds, mats, 1, codes, &so));
    const uint8_t bad[] = {0x24, 0, 0x04, 0x00, 0x00};
    CHECK(!MMI::PS2SkinMesh(v.data(), v.size(), bad, sizeof bad, mats, 2, codes, &so));
}

static Quat Q(float x, float y, float z, float w) { return {x, y, z, w}; }

static void Tracks() {
    AnimTrack tr;
    // rotation keys: identity, then 90 degrees about z (s16 / 32767)
    const int16_t r[8] = {0, 0, 0, 32767, 0, 0, 23170, 23170};
    tr.rot.assign(r, r + 8);
    const int16_t p[6] = {0, 0, 0, 32767, -32767, 16384};
    tr.pos.assign(p, p + 6);
    tr.scale = 2.0f;
    Quat q0 = TrackRotation(tr, 0.0f), q1 = TrackRotation(tr, 1.0f), qh = TrackRotation(tr, 0.5f);
    CHECK(near(q0.w, 1.0f, 1e-6f) && near(q0.z, 0.0f, 1e-6f));
    CHECK(near(q1.z, 23170.0f / 32767.0f, 1e-6f) && near(q1.w, 23170.0f / 32767.0f, 1e-6f));
    // halfway: the slerp gives 45 degrees (sin / cos of 22.5) within the VU0 polynomial's error
    CHECK(near(qh.z, std::sin(0.3926991f), 2e-4f) && near(qh.w, std::cos(0.3926991f), 2e-4f));
    const Vec3 ph = TrackPosition(tr, 0.5f);
    CHECK(near(ph.x, 1.0f, 1e-4f) && near(ph.y, -1.0f, 1e-4f) && near(ph.z, 0.5f + 0.5f / 32767.0f * 0, 1e-3f));
    // Interpolate: the ends, and the shorter arc (b with the opposite sign)
    const Quat a = Q(0, 0, 0, 1), b = Q(0, 0, -0.70710677f, -0.70710677f);
    const Quat i0 = Interpolate(a, b, 0.0f), i1 = Interpolate(a, b, 1.0f), ih = Interpolate(a, b, 0.5f);
    CHECK(near(i0.w, 1.0f, 1e-4f));
    CHECK(near(i1.z, 0.70710677f, 1e-4f) && near(i1.w, 0.70710677f, 1e-4f));
    CHECK(near(ih.z, std::sin(0.3926991f), 2e-4f) && near(ih.w, std::cos(0.3926991f), 2e-4f));
    // CAnimObject::Update: 90 degrees about z maps x to y (row vectors), the position is the translation
    const Mat4 m = PoseMatrix(Q(0, 0, 0.70710677f, 0.70710677f), {1, 2, 3});
    CHECK(near(m.m[0][0], 0.0f, 1e-6f) && near(m.m[0][1], 1.0f, 1e-6f) && near(m.m[1][0], -1.0f, 1e-6f));
    CHECK(m.m[3][0] == 1 && m.m[3][1] == 2 && m.m[3][2] == 3 && m.m[3][3] == 1);
}

static AnimTrack Constant(const Quat& q, const Vec3& p) {
    AnimTrack t;
    t.rot = {int16_t(q.x * 32767), int16_t(q.y * 32767), int16_t(q.z * 32767), int16_t(q.w * 32767)};
    t.pos = {int16_t(p.x * 32767), int16_t(p.y * 32767), int16_t(p.z * 32767)};
    t.scale = 1.0f;
    return t;
}

static void Pose() {
    AnimationSet set;
    set.bones.resize(3);
    set.bones[0].nameCrc = CalcStrCRC("root");
    set.bones[1].nameCrc = CalcStrCRC("sld1_ct_lf_thumbA");
    set.bones[1].rot = Q(0, 0.6f, 0, 0.8f);
    set.bones[1].pos = {0.25f, 0, 0};
    set.bones[2].nameCrc = CalcStrCRC("spine");
    Animation a, b;
    for (int i = 0; i < 3; ++i) a.tracks.push_back(Constant(Q(0, 0, 0, 1), {0.5f, 0, 0}));
    for (int i = 0; i < 3; ++i) b.tracks.push_back(Constant(Q(0, 0, 0, 1), {0, 0.5f, 0}));
    std::vector<BonePose> pose(3);
    pose[0].pos = {9, 9, 9};
    EvaluatePose(set, a, &b, 0.3f, 0.25f, nullptr, 2.0f, &pose);
    CHECK(pose[0].pos.x == 9);  // bone 0 is the root motion's
    CHECK(near(pose[2].pos.x, 0.375f, 1e-4f) && near(pose[2].pos.y, 0.125f, 1e-4f));
    // the fade from the saved pose
    std::vector<BonePose> saved(3);
    for (auto& s : saved) s.pos = {0, 0, 1};
    EvaluatePose(set, a, nullptr, 0.3f, 0.0f, &saved, 0.25f, &pose);
    CHECK(near(pose[2].pos.x, 0.125f, 1e-4f) && near(pose[2].pos.z, 0.75f, 1e-4f));
    // far: s_LODBones take the bind pose
    const std::vector<bool> far = SoldierAnimatedBones(set, true), close = SoldierAnimatedBones(set, false);
    CHECK(far.size() == 3 && far[0] && !far[1] && far[2]);
    CHECK(close[0] && close[1] && close[2]);
    EvaluatePose(set, a, nullptr, 0.3f, 0.0f, nullptr, 2.0f, &pose, &far);
    CHECK(pose[1].rot.y == 0.6f && pose[1].pos.x == 0.25f && near(pose[2].pos.x, 0.5f, 1e-4f));
    CHECK(SoldierFar({0, 0, 0}, {0, 0, 6}, 1.0f) && !SoldierFar({0, 0, 0}, {0, 0, 6}, 1.25f));
    CHECK(set.Find(0x1234) < 0);
}

static void Bones() {
    // root 0 -> 1 (named 0xa) -> 2 (0xb); 0 -> 3 (0xb, the skinned mesh's object)
    Scene sc;
    sc.nodes.resize(4);
    sc.nodes[0].child = 1;
    sc.nodes[1].parent = 0, sc.nodes[1].child = 2, sc.nodes[1].sibling = 3, sc.nodes[1].nameCrc = 0xa;
    sc.nodes[2].parent = 1, sc.nodes[2].nameCrc = 0xb;
    sc.nodes[3].parent = 0, sc.nodes[3].nameCrc = 0xb;
    sc.nodes[1].local.m[3][0] = 1;
    sc.nodes[2].local.m[3][1] = 2;
    for (auto& n : sc.nodes) n.dirty = true;
    // ZeroBaseNode::Find: post order from the deepest first child: 2 before 3
    CHECK(sc.FindNode(0, 0xb) == 2 && sc.FindNode(0, 0xa) == 1 && sc.FindNode(0, 0xc) < 0);
    Mesh m;
    m.skin = true;
    m.boneIndex = {1, 2};  // depth-first from the root: 0, 1, 2, 3
    Mat4 bind0, bind1;
    bind0.m[3][2] = 5;
    bind1.m[0][0] = 2;
    m.bind = {bind0, bind1};
    sc.meshes.push_back(m);
    sc.nodes[3].mesh = 0;
    CHECK(sc.BindSkin(3));
    CHECK(sc.nodes[3].bones.size() == 2 && sc.nodes[3].bones[0] == 1 && sc.nodes[3].bones[1] == 2);
    std::vector<Mat4> out;
    sc.SkinMatrices(3, &out);
    CHECK(out.size() == 2);
    if (out.size() == 2) {
        CHECK(out[0].m[3][0] == 1 && out[0].m[3][2] == 5);                    // bind0 x world(1)
        CHECK(out[1].m[0][0] == 2 && out[1].m[3][0] == 1 && out[1].m[3][1] == 2);  // bind1 x world(2)
    }
    // a ZeroPaletteMesh: identity binds (the bones' world matrices as they are), a hidden bone (flag 2 on it or on a
    // node above it) the null matrix
    sc.meshes[0].palette = true;
    sc.meshes[0].bind = {Mat4{}, Mat4{}};
    sc.SkinMatrices(3, &out);
    CHECK(out.size() == 2 && out[0].m[3][0] == 1 && out[0].m[3][2] == 0 && out[0].m[0][0] == 1 &&
          out[1].m[3][1] == 2 && out[1].m[0][0] == 1);
    sc.nodes[1].flags = 2;
    sc.SkinMatrices(3, &out);
    CHECK(out.size() == 2 && out[0].m[0][0] == 0 && out[0].m[3][0] == 0 && out[0].m[3][3] == 0 &&
          out[1].m[1][1] == 0 && out[1].m[3][1] == 0);
    sc.nodes[1].flags = 0x10;  // the port's clone flag (ZeroWorld::Clone): drawn
    sc.SkinMatrices(3, &out);
    CHECK(out.size() == 2 && out[0].m[0][0] == 1 && out[1].m[3][1] == 2);
    sc.nodes[1].flags = 0;
    sc.meshes[0].palette = false;
    sc.meshes[0].bind = {bind0, bind1};
    Mat4 parent, child;
    parent.m[3][0] = 12;
    child.m[3][1] = 7;
    sc.SetLocal(0, parent);
    sc.SetLocal(1, child);
    sc.SetLocal(2, child);
    CHECK(sc.World(2).Translation().x == 12 && sc.World(2).Translation().y == 14);
    sc.SetLocal(1, Mat4{});
    CHECK(sc.World(2).Translation().y == 7);
    // SkinBind is its inverse: bind x bone world = the mesh's world
    Mat4 meshW, boneW;
    meshW.m[3][0] = 3;
    boneW.m[0][0] = 0, boneW.m[0][1] = 1, boneW.m[1][0] = -1, boneW.m[1][1] = 0, boneW.m[3][1] = 4;
    const Mat4 r = Mul(SkinBind(meshW, boneW), boneW);
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) CHECK(near(r.m[i][j], meshW.m[i][j], 1e-6f));
}

// a vertex qword of a shadow volume record: x y z, the matrix count, two weights (/ 256)
static void ShadowVertexQword(std::vector<uint8_t>& b, float x, float y, float z, uint8_t count, uint8_t w0,
                              uint8_t w1) {
    const size_t at = b.size();
    b.resize(at + 16, 0);
    const float f[3] = {x, y, z};
    std::memcpy(b.data() + at, f, 12);
    b[at + 12] = count;
    b[at + 13] = w0;
    b[at + 14] = w1;
}

static void ShadowVolumes() {
    using fsw::import::ps2::DecodeShadowVolumeRecord;
    using fsw::import::ps2::ShadowRecordStats;
    std::vector<uint8_t> v;
    ShadowVertexQword(v, 0, 0, 0, 1, 0, 0);
    ShadowVertexQword(v, 1, 0, 0, 1, 0, 0);
    ShadowVertexQword(v, 0, 1, 0, 1, 0, 0);
    ShadowVertexQword(v, 0, 0, 1, 2, 64, 0);
    // packet of 8: load A = bone 0; three transforms (triangle 0, face 0 in store slot 0); edge (0,1) with store
    // slot 0; edge (1,2) with cached vertex 0; edge (2,0) with array vertex 3 (two matrices: load A B first);
    // the triangle of cached vertices 0 1 2; a packet of 1: cached 0 1 2 again; end
    const uint8_t cmds[] = {8,    0x41, 0,    0x00, 0x00, 0x00, 0xc0, 0x00, 0xd1, 0x00, 0x43, 0, 1,
                            0xe2, 0x03, 0x00, 0x80, 0x81, 0x82, 0xf0, 0x01, 0x80, 0x81, 0x82, 0xff};
    ShadowVolumeGeometry g;
    std::string err;
    ShadowRecordStats st;
    CHECK(DecodeShadowVolumeRecord(v.data(), v.size(), cmds, sizeof cmds, &g, &err, &st));
    CHECK(err.empty());
    CHECK(st.packets == 2 && st.triangles == 3 && st.edgeQuads == 3 && st.countMismatches == 0);
    CHECK(g.vertices.size() == 4 && g.faces.size() == 5 && g.triangles.size() == 9 && g.boneCount == 2);
    CHECK(g.vertices[3].count == 2 && g.vertices[3].bones[0] == 0 && g.vertices[3].bones[1] == 1);
    CHECK(near(g.vertices[3].weights[0], 0.25f, 1e-6f));
    const ShadowTriangle& t0 = g.triangles[0];
    CHECK(t0.v[0] == 0 && t0.v[1] == 1 && t0.v[2] == 2 && t0.face[0] == 0 && t0.face[2] == 0);
    // edge (0,1) against store slot 0 (face 0 itself): (A cur, A nb, B nb), (B nb, B cur, A cur)
    CHECK(g.triangles[1].v[0] == 0 && g.triangles[1].v[1] == 0 && g.triangles[1].v[2] == 1);
    CHECK(g.triangles[2].v[0] == 1 && g.triangles[2].v[1] == 1 && g.triangles[2].v[2] == 0);
    // edge (1,2) with cached vertex 0: the neighbour face (1, 0, 2)
    const ShadowTriangle& t3 = g.triangles[3];
    CHECK(t3.v[0] == 1 && t3.v[2] == 2 && t3.face[0] == 0 && t3.face[1] == 1 && t3.face[2] == 1);
    CHECK(g.faces[1].p == 1 && g.faces[1].q == 0 && g.faces[1].r == 2);
    // edge (2,0) with array vertex 3 (a new vertex, not cached): the face (2, 3, 0)
    CHECK(g.faces[2].p == 2 && g.faces[2].q == 3 && g.faces[2].r == 0);
    CHECK(g.triangles[5].face[1] == 2 && g.triangles[6].v[0] == 0 && g.triangles[6].face[0] == 2);
    // the cached-vertex triangles reuse vertices 0 1 2 and make faces of their own
    CHECK(g.triangles[7].v[0] == 0 && g.triangles[7].face[0] == 3 && g.triangles[8].face[0] == 4);

    // a wrong packet count is counted, not an error
    const uint8_t miss[] = {2, 0x41, 0, 0x00, 0x00, 0x00, 0xff};
    CHECK(DecodeShadowVolumeRecord(v.data(), v.size(), miss, sizeof miss, &g, &err, &st) && st.countMismatches == 1);
    // errors: 0x40 (a break), a cached vertex not written, no end, an edge before a triangle, a vertex past the
    // array, a matrix slot not loaded
    const uint8_t e1[] = {1, 0x40, 0xff}, e2[] = {1, 0x85, 0xff}, e3[] = {1, 0x41, 0, 0x00};
    const uint8_t e4[] = {1, 0xc0, 0x00, 0xff}, e5[] = {1, 0x41, 0, 0, 0, 0, 0xe0, 0x09, 0x00, 0xff}, e6[] = {1, 0x00, 0xff};
    CHECK(!DecodeShadowVolumeRecord(v.data(), v.size(), e1, sizeof e1, &g, &err));
    CHECK(!DecodeShadowVolumeRecord(v.data(), v.size(), e2, sizeof e2, &g, &err));
    CHECK(!DecodeShadowVolumeRecord(v.data(), v.size(), e3, sizeof e3, &g, &err));
    CHECK(!DecodeShadowVolumeRecord(v.data(), v.size(), e4, sizeof e4, &g, &err));
    CHECK(!DecodeShadowVolumeRecord(v.data(), v.size(), e5, sizeof e5, &g, &err));
    CHECK(!DecodeShadowVolumeRecord(v.data(), v.size(), e6, sizeof e6, &g, &err) && !err.empty());

    // the 5:5:5 normal: +z packs to (15, 15, 30), decodes to (0, 0, 1); a zero normal packs to 15 per channel
    const uint16_t cz = ShadowNormalColour({0, 0, 5});
    CHECK(cz == (15 | 15 << 5 | 30 << 10));
    const Vec3 dz = ShadowNormalDecode(cz);
    CHECK(near(dz.x, 0, 1e-6f) && near(dz.y, 0, 1e-6f) && near(dz.z, 1, 1e-6f));
    CHECK(ShadowNormalColour({0, 0, 0}) == (15 | 15 << 5 | 15 << 10));
    CHECK(ShadowNormalColour({-1, 0, 0}) == (0 | 15 << 5 | 15 << 10));

    // extrusion: one triangle facing +z; moved 50 units away from a light it faces, kept for one behind it
    ShadowVolumeGeometry one;
    for (int i = 0; i < 3; ++i) {
        ShadowVertex sv;
        sv.pos[0] = i == 1 ? 1.0f : 0.0f;
        sv.pos[1] = i == 2 ? 1.0f : 0.0f;
        one.vertices.push_back(sv);
    }
    one.faces.push_back({0, 1, 2});
    one.triangles.push_back({{0, 1, 2}, {0, 0, 0}});
    one.boneCount = 1;
    Mat4 bone;
    bone.m[3][0] = 10.0f;  // a translation: the corners are skinned first
    std::vector<Vec3> corners;
    CHECK(BuildShadowVolume(one, &bone, 1, {0, 0, 1}, &corners) && corners.size() == 3);
    CHECK(near(corners[1].x, 11.0f, 1e-6f) && near(corners[1].z, -50.0f, 1e-6f));
    CHECK(BuildShadowVolume(one, &bone, 1, {0, 0, -1}, &corners) && near(corners[0].z, 0.0f, 1e-6f));
    // Opposite faces sharing all vertices need both projected endpoints.
    one.faces.push_back({0, 2, 1});
    one.triangles.push_back({{0, 1, 2}, {1, 1, 1}});
    std::vector<fsw::render::Vertex> projected;
    Mat4 view, projection;
    view.m[3][0] = 5;
    projection.m[2][3] = -1;
    CHECK(ProjectShadowVolume(one, &bone, 1, {0, 0, 1}, view, projection, projected));
    CHECK(projected.size() == 6 && projected[1].w == 51 && projected[4].w == 1);
    CHECK(projected[1].x == 16 - 1728 * 51 && projected[4].x == 16 - 1728);
    // the indexed form: each vertex's two endpoints once, the corners index them; expanded it is the same list
    std::vector<fsw::render::Vertex> endpoints;
    std::vector<uint16_t> cornerIndex;
    CHECK(ProjectShadowVolumeIndexed(one, &bone, 1, {0, 0, 1}, view, projection, endpoints, cornerIndex));
    CHECK(endpoints.size() == 6 && cornerIndex.size() == projected.size());
    // Vertex has padding between fog and w. Compare the attributes, not the padding bytes.
    const auto attributes = [](const fsw::render::Vertex& v) {
        return std::tie(v.x, v.y, v.z, v.r, v.g, v.b, v.a, v.s, v.t, v.q, v.fog, v.w);
    };
    bool same = cornerIndex.size() == projected.size();
    for (size_t i = 0; same && i < cornerIndex.size(); ++i)
        same = cornerIndex[i] < endpoints.size() &&
               attributes(endpoints[cornerIndex[i]]) == attributes(projected[i]);
    CHECK(same);
    CHECK(cornerIndex[1] == 3 && cornerIndex[4] == 2);
    one.triangles.pop_back();
    one.faces.pop_back();
    // a light at right angles: dot 0, the sign flag stays clear, the corner moves
    CHECK(BuildShadowVolume(one, &bone, 1, {1, 0, 0}, &corners) && near(corners[2].x, -40.0f, 1e-6f));
    // two-matrix blend: A p w0 + B p (1 - w0)
    one.vertices[1].count = 2;
    one.vertices[1].bones[1] = 1;
    one.vertices[1].weights[0] = 0.25f;
    one.boneCount = 2;
    Mat4 two[2];
    two[1].m[3][1] = 4.0f;
    CHECK(!BuildShadowVolume(one, two, 1, {0, 0, -1}, &corners));
    CHECK(BuildShadowVolume(one, two, 2, {0, 0, -1}, &corners));
    CHECK(near(corners[1].x, 1.0f, 1e-6f) && near(corners[1].y, 3.0f, 1e-6f));
}

int main() {
    Trig();
    Skin();
    Tracks();
    Pose();
    Bones();
    ShadowVolumes();
    if (g_failures) {
        std::fprintf(stderr, "skin_tests: %d failures\n", g_failures);
        return 1;
    }
    std::printf("skin_tests: ok\n");
    return 0;
}
