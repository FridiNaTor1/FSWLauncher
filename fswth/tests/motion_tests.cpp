// Bodies in motion against the original's: a ragdoll dropped, a grenade thrown, a prop pushed or blown up, a car driven or on its path, in a level that has come to
// rest. Reads what tools/th/physicstrace.py recorded, does the same here and compares every body after each world step.
//   th_motion_tests LEVEL FILE [SHOW [NUDGE]]    SHOW: prints that body's steps, or write=OUT: writes our own run in the same words;
//                                                NUDGE: before that step every loose body goes 4 um up or down in turns, and by a
//                                                float's last digit to the side (15 um at 176 m)
//   th_motion_tests                              the same three twice in one level: both times the same to the bit
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <utility>

#include "fswth/effects/CExplosion.h"
#include "fswth/libraries/physics/Constraints.h"
#include "fswth/libraries/physics/Vehicle.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleStreamPlayer.h"
#include "fswth/objects/havok/CRagdollSkeleton.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/tests/level_setup.h"

using namespace fswth;

static int failures;
#define CHECK(x) ((x) ? void() : (++failures, std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x), void()))

static constexpr float STEP = 0.033f * 0.25f;

struct State {
    hkVector4 place, axes[2], speed, spin;
};
using Frame = std::map<std::string, State>;

static State StateOf(const CHavokBody *body) {
    const hkMotion &m = body->m_motion;
    return {m.m_transform.m_translation, {m.m_transform.m_rotation.m_col0, m.m_transform.m_rotation.m_col1}, m.m_linearVelocity, m.m_angularVelocity};
}

static std::unique_ptr<CExplosion> s_pBlast;
static CPhysicalVehicle *s_pOnPath;  // a car on a recorded path

static void Blast(std::istream &line) {
    ZeroVector3 at;
    line >> at.x >> at.y >> at.z;
    s_pBlast = std::make_unique<CExplosion>(at);
    s_pBlast->_fRadius = 9;
    s_pBlast->_fRigidBodyFactor = 4;
    s_pBlast->_fBreakableRadius = 0.5f;
}

// The bodies whose names the recording uses: their number, or r and the bone
static std::map<std::string, CHavokBody *> Begin(std::istringstream line) {
    CHavokManager &manager = CHavokManager::Get();
    std::map<std::string, CHavokBody *> bodies;
    for (auto *n = manager._kAllBodies.Minimum(); n; n = n->Next())
        bodies[std::to_string(n->info->_lID)] = n->info;
    std::string kind;
    line >> kind;
    if (kind == "ragdoll") {
        float at[3], speed[3];
        line >> at[0] >> at[1] >> at[2] >> speed[0] >> speed[1] >> speed[2];
        const CRagdollSkeleton &skeleton = *manager.GetRagdollSkeleton();
        const int group = manager.CreateFilterGroup();
        std::map<uint32_t, CHavokBody *> bones;
        for (int i = 0; i < skeleton.GetRigidBodyDescriptorCount(); i++) {
            ZeroHavokRBDescriptor *rb = skeleton.GetRigidBodyDescriptor(i);
            CHavokBody *body = manager.CreateRigidBody(rb, group);
            ZeroMatrix matrix = rb->_worldMatrix;
            matrix.posit___.x += at[0], matrix.posit___.y += at[1], matrix.posit___.z += at[2];
            body->SetWorldMatrix(matrix);
            CHavokUtils::SetEntityFilterLayer(body, HK_LAYER_RAGDOLL);
            manager.AttachBody(body, true);
            body->m_motion.m_linearVelocity = {speed[0], speed[1], speed[2]};
            bodies["r" + std::to_string(i)] = bones[rb->_transFormCRC.crc] = body;
        }
        for (int i = 0; i < skeleton.GetConstraintDescriptorCount(); i++) {
            ZeroHavokCSDescriptor *cs = skeleton.GetConstraintDescriptor(i);
            manager.AttachConstraint(manager.CreateConstraint(cs, bones[cs->_RB1TransformCRC.crc], bones[cs->_RB2TransformCRC.crc], false));
        }
        return bodies;
    }
    if (kind == "grenade") {
        CProjectile grenade;
        grenade._eType = CProjectile::PR_HANDGRENADE;
        line >> grenade._kPos.x >> grenade._kPos.y >> grenade._kPos.z >> grenade._kDir.x >> grenade._kDir.y >> grenade._kDir.z;
        grenade.CreateGrenadeBody();
        bodies["r0"] = std::exchange(grenade._pGrenadeBody, nullptr);
        return bodies;
    }
    if (kind == "explosion") {
        Blast(line);
        return bodies;
    }
    std::string key;
    line >> key;
    const CRC name(static_cast<int>(std::stoul(key, nullptr, 16)));
    CVehicle *vehicle = nullptr;
    for (auto *n = CPropManager::Get()._kVehicles.Minimum(); n; n = n->Next())
        if (n->key == name)
            vehicle = n->info;
    if (kind == "break") {
        CProp *prop = vehicle ? vehicle : CPropManager::Get().FindProp(name);
        CHECK(prop);
        CRandomManager::Get().GetPropRand().SetSeed(1);
        CHECK(prop->ApplyDamage(DAMAGE_DEFAULT, 0x7fff, ZeroVector3(0.0f, 0.0f, 0.0f), DAMAGE_SCORE_TYPE(0), nullptr));
    } else if (kind == "push") {
        CProp *prop = CPropManager::Get().FindProp(name);
        CHECK(prop && prop->_pRigidBody);
        hkVector4 &speed = prop->_pRigidBody->m_motion.m_linearVelocity;
        prop->_pRigidBody->activate();
        line >> speed.x >> speed.y >> speed.z;
    } else if (kind == "path") {
        std::string stream;
        line >> stream;
        CHECK(vehicle && vehicle->_pPhysicalVehicle);
        s_pOnPath = vehicle->_pPhysicalVehicle;
        new CPhysicalVehicleStreamPlayer(s_pOnPath, stream.c_str(), nullptr, true);  // the car holds it
        CHECK(s_pOnPath->_pController);
    } else {
        CHECK(vehicle && vehicle->_pPhysicalVehicle);
        CPhysicalVehicle &car = *vehicle->_pPhysicalVehicle;
        car.UnPin();
        car._pBody->activate();
        hkVehicleDriverInputAnalogStatus &stick = *car._pVehicleInstance->m_deviceStatus;
        line >> stick.m_positionX >> stick.m_positionY;
        stick.m_handbrakeButtonPressed = stick.m_reverseButtonPressed = false;
    }
    return bodies;
}

static void Compare(const char *path, const std::string &show, int nudge) {
    std::ifstream in(path);
    std::string text;
    std::getline(in, text);
    std::printf("%s\n", text.c_str());
    const auto bodies = Begin(std::istringstream(text));
    if (const size_t also = text.find(" + "); also != std::string::npos) {
        std::istringstream line(text.substr(also + 3));
        Blast(line);
    }
    std::map<std::string, hkVector4> start;
    for (const auto &[name, body] : bodies)
        start[name] = body->m_motion.m_transform.m_translation;
    std::ofstream own;  // our own bodies in the recording's words, to measure a nudged run against
    if (show.starts_with("write="))
        own.open(show.substr(6));
    if (own.is_open())
        own << text << '\n';
    struct Worst {
        float place = 0, turn = 0, speed = 0, spin = 0, way = 0;
        int steps = 0, moved[3] = {-1, -1, -1};
        hkVector4 there, here, last;
    };
    std::map<std::string, Worst> worst;
    int step = -1, unknown = 0;
    while (std::getline(in, text)) {
        std::istringstream line(text);
        std::string name;
        line >> name;
        if (name == "step") {
            line >> step;
            const float age = static_cast<float>((step - 1) / 4) * 0.033f;
            if (s_pBlast && step % 4 == 1 && age < 0.5f)
                s_pBlast->ApplyForce(0.033f, 1 - age / 0.5f);
            if (s_pOnPath && step % 4 == 1)
                s_pOnPath->Update(0.033f);
            if (step == nudge)  // as much as a float's last digit is out there: what this changes is no rule's fault
                for (float up = 4e-6f; const auto &[other, body] : bodies)
                    if (body->m_world && !body->isFixedOrKeyframed()) {
                        hkVector4 &at = body->m_motion.m_centerOfMass;
                        at.y += up = -up;
                        at.x = std::nextafter(at.x, up * FLT_MAX), at.z = std::nextafter(at.z, up * -FLT_MAX);
                    }
            if (step)
                CHavokManager::Get()._pHKWorld->stepDeltaTime(STEP);
            if (own.is_open())
                own << text << '\n';
            continue;
        }
        State there;
        for (hkVector4 *v : {&there.place, &there.axes[0], &there.axes[1], &there.speed, &there.spin})
            line >> v->x >> v->y >> v->z;
        const auto body = bodies.find(name);
        if (body == bodies.end()) {
            unknown++;
            continue;
        }
        const State here = StateOf(body->second);
        if (own.is_open()) {
            own << name << std::setprecision(9);
            for (const hkVector4 *v : {&here.place, &here.axes[0], &here.axes[1], &here.speed, &here.spin})
                own << ' ' << v->x << ' ' << v->y << ' ' << v->z;
            own << '\n';
        }
        Worst &w = worst[name];
        const float place = (here.place - there.place).length3();
        const float turn = std::max((here.axes[0] - there.axes[0]).length3(), (here.axes[1] - there.axes[1]).length3());
        if (w.steps++)
            w.way += (there.place - w.last).length3();
        w.last = w.there = there.place, w.here = here.place;
        w.place = std::max(w.place, place);
        w.turn = std::max(w.turn, turn);
        w.speed = std::max(w.speed, (here.speed - there.speed).length3());
        w.spin = std::max(w.spin, (here.spin - there.spin).length3());
        static constexpr float LIMITS[] = {0.0001f, 0.001f, 0.01f};
        for (int i = 0; i < 3; i++)
            if (w.moved[i] < 0 && place > LIMITS[i])
                w.moved[i] = step;
        if (name == show)
            std::printf("%4d there %9.4f %9.4f %9.4f v %8.4f %8.4f %8.4f w %8.4f %8.4f %8.4f\n     here  %9.4f %9.4f %9.4f v %8.4f %8.4f %8.4f w %8.4f %8.4f %8.4f\n",
                    step, there.place.x, there.place.y, there.place.z, there.speed.x, there.speed.y, there.speed.z, there.spin.x, there.spin.y, there.spin.z,
                    here.place.x, here.place.y, here.place.z, here.speed.x, here.speed.y, here.speed.z, here.spin.x, here.spin.y, here.spin.z);
    }
    std::printf("body  steps   way m   apart m    turn   speed    spin   first step 0.1 mm, 1 mm, 1 cm apart     at the end apart m\n");
    for (const auto &[name, w] : worst)
        std::printf("%-5s %5d %7.2f %9.5f %7.4f %7.4f %7.3f   %5d %5d %5d   %9.5f\n", name.c_str(), w.steps, w.way, w.place, w.turn, w.speed, w.spin,
                w.moved[0], w.moved[1], w.moved[2], (w.there - w.here).length3());
    int only = 0;
    for (const auto &[name, body] : bodies)
        if (const float way = (body->m_motion.m_transform.m_translation - start[name]).length3(); !worst.contains(name) && way > 0.0001f) {
            only++;
            std::printf("%-5s moves only here, %.4f m\n", name.c_str(), way);
        }
    CHECK(step > 0 && !unknown && !only);
}

// One number over every step of every body
static uint32_t Twice(test::LevelSetup &setup, const std::filesystem::path &path) {
    uint32_t hash = 2166136261u;
    for (const char *what : {"ragdoll -100 1.5 10 1 0 0.5", "push 0735663c 3 4 1", "drive 6dfaf51f 0.3 -1"}) {
        std::string error;
        CHECK(setup.Load(path, error));
        CHavokManager::Get().InitLoaded();
        const auto bodies = Begin(std::istringstream(what));
        for (int i = 0; i < 240; i++) {
            CHavokManager::Get()._pHKWorld->stepDeltaTime(STEP);
            for (const auto &[name, body] : bodies) {
                const State s = StateOf(body);
                for (const hkVector4 &v : {s.place, s.speed, s.spin})
                    for (int k = 0; k < 3; k++)
                        hash = (hash ^ std::bit_cast<uint32_t>(v[k])) * 16777619u;
            }
        }
        setup.Unload();
    }
    return hash;
}

int main(int argc, char **argv) {
    const char *install = std::getenv("FSW_TEST_TH_INSTALL");
    if (!install) {
        std::puts("skipped: FSW_TEST_TH_INSTALL is not set");
        return 77;
    }
    const std::filesystem::path chapters = std::filesystem::path(install) / "chapters";
    test::LevelSetup setup;
    std::string error;
    CHECK(setup.Begin(install, error));
    if (argc > 2) {
        if (!setup.Load(chapters / (std::string(argv[1]) + ".pak"), error)) {
            std::printf("%s: %s\n", argv[1], error.c_str());
            return 1;
        }
        CHavokManager::Get().InitLoaded();
        Compare(argv[2], argc > 3 ? argv[3] : "", argc > 4 ? std::atoi(argv[4]) : -1);
        setup.Unload();
    } else {
        const uint32_t first = Twice(setup, chapters / "BD_startbusdepot.pak"), second = Twice(setup, chapters / "BD_startbusdepot.pak");
        CHECK(first == second);
        std::printf("motion %08x\n", first);
    }
    std::printf("%d failures\n", failures);
    return failures != 0;
}
