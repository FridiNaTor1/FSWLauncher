// Every level loaded the way the game does it: the pak's tables (InitLevel), then the objects of its world file and the
// static props. What the managers hold is compared with the records. Needs the installed game (FSW_TEST_TH_INSTALL).
// th_level_object_tests LEVEL DUMP [REST]: with the original's objects and bodies (tools/th/leveldump.py)
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/effects/particles/CParticleWind.h"
#include "fswth/import/animation.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/libraries/zero/ZeroRandom.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleStreamPlayer.h"
#include "fswth/objects/special_assets/CAirstrikeChopper.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CPhysWorld.h"
#include "fswth/spawning/cores/CVehicleCore.h"
#include "fswth/utility/CBitStream.h"
#include "level_dump.h"
#include "level_setup.h"
#include "scene/anim.h"

using namespace fswth;

static int failures;
static std::string level;
static bool verbose;  // one level is asked for
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("%s: %s:%d: %s\n", level.c_str(), __FILE__, __LINE__, #x); \
            failures++; \
        } \
    } while (0)

static double Since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

template <typename T>
static bool SamePlace(const ZeroMatrix &a, const T &b) {
    float place[3];
    std::memcpy(place, reinterpret_cast<const char *>(&b) + 48, sizeof place);
    return a.posit___.x == place[0] && a.posit___.y == place[1] && a.posit___.z == place[2];
}

// The unpacked clips against the importer's own reading of the same bytes
static void Animations(size_t &clips) {
    CPageAnimCache &cache = g_AnimCache;
    for (uint32_t i = 0; i < GetPAK()->count(import::ANIMATION_SET); i++) {
        import::AnimationSetFile file;
        fsw::scene::AnimationSet expected;
        std::string error;
        CHECK(file.read(*GetPAK(), i, &error) && import::UnpackSet(file, expected, &error));
        AnimationSet *set = AnimDatabaseManager::Get().GetAnimationSet(CRC(static_cast<int>(file.nameCrc)));
        CHECK(set && set->_BoneCount == int(expected.bones.size()) && set->_AnimCount == int(expected.anims.size()));
        if (!set)
            continue;
        int wrong = 0;
        for (const fsw::scene::Animation &clip : expected.anims) {
            CAnimation *anim = set->Find(CRC(static_cast<int>(clip.nameCrc)));
            if (!anim) {
                wrong++;
                continue;
            }
            clips++;
            cache.UnpackAnim(anim);
            bool good = anim->_pUnpacked && anim->_pUnpacked->_TrackCount == int(clip.tracks.size()) &&
                    anim->GetEventCount() == int(clip.events.size()) && anim->_Duration == clip.duration;
            for (size_t n = 0; good && n < clip.tracks.size(); n++) {
                const CAnimTrack *track = anim->Get(int(n));
                const fsw::scene::AnimTrack &keys = clip.tracks[n];
                good = track->_RotCount == keys.RotKeys() && track->_PosCount == keys.PosKeys();
                for (float t : {0.0f, 0.37f, 1.0f}) {
                    if (good && track->_PosCount) {
                        const ZeroVector3 a = track->GetPosition(t, nullptr);
                        const auto b = fsw::scene::TrackPosition(keys, t);
                        good = std::abs(a.x - b.x) + std::abs(a.y - b.y) + std::abs(a.z - b.z) < 1e-4f;
                    }
                    // Far apart keys: a straight way between them here, an arc there
                    const int key = int(t * float(keys.RotKeys() - 1));
                    bool near = true;
                    if (t > 0 && key + 1 < keys.RotKeys()) {
                        float dot = 0;
                        for (size_t k = size_t(key) * 4; k < size_t(key) * 4 + 4; k++)
                            dot += float(keys.rot[k]) * float(keys.rot[k + 4]);
                        near = dot > 0.9f * 32767 * 32767;
                    }
                    if (good && track->_RotCount && near) {
                        const ZeroQuaternion a = track->GetRotation(t, nullptr);
                        const fsw::scene::Quat b = fsw::scene::TrackRotation(keys, t);
                        good = std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.s * b.w) > 0.999f;
                    }
                }
            }
            for (int n = 0; good && n < anim->GetEventCount(); n++)
                good = anim->GetEvents()[n]._Time == clip.events[size_t(n)].time &&
                        uint32_t(anim->GetEvents()[n]._Name.GetCRC()) == clip.events[size_t(n)].id;
            if (!good)
                std::printf("  clip %08x of set %08x: %d tracks (%zu), %d events (%zu), duration %f (%f)\n", clip.nameCrc,
                        file.nameCrc, anim->_pUnpacked ? anim->_pUnpacked->_TrackCount : -1, clip.tracks.size(),
                        anim->GetEventCount(), clip.events.size(), double(anim->_Duration), double(clip.duration));
            wrong += !good;
        }
        CHECK(wrong == 0);
        if (wrong)
            std::printf("  set %08x: %d of %zu clips differ\n", file.nameCrc, wrong, expected.anims.size());
    }
}

// Every prop through a save and back: the second save has the same bits
static uint32_t SaveProps(CBitStream &stream, TLoadSavePass pass) {
    const CPropManager &props = CPropManager::Get();
    for (auto *node = props._kProps.Minimum(); node; node = node->Next())
        node->info->LoadSave(&stream, pass);
    for (auto *node = props._kAnimProps.Minimum(); node; node = node->Next())
        node->info->LoadSave(&stream, pass);
    for (auto *node = props._kStaticProps.Minimum(); node; node = node->Next())
        node->info->LoadSave(&stream, pass);
    return stream.TellBit();
}

static void Run(double &ms) {
    CHavokManager &havok = CHavokManager::Get();
    havok.InitLoaded();
    const auto start = std::chrono::steady_clock::now();
    for (int n = 0; n < 300; n++) {
        CPropManager::Get().Update(0.033f);
        havok.Update(0.033f);
    }
    ms = Since(start) / 300;
    int wild = 0;
    for (auto *node = havok._kAllBodies.Minimum(); node; node = node->Next()) {
        const hkVector4 &at = node->info->getPosition();
        wild += !(std::isfinite(at.x) && std::isfinite(at.y) && std::isfinite(at.z) && at.y > -50 && at.y < 200);
    }
    CHECK(!wild);
    CBitStream first(4 << 20), second(4 << 20);
    const uint32_t bits = SaveProps(first, LSP_SAVE);
    first.SeekBit(0);
    CHECK(SaveProps(first, LSP_LOAD) == bits);
    CHECK(SaveProps(second, LSP_SAVE) == bits);
    CHECK(!std::memcmp(first.GetBuffer(), second.GetBuffer(), bits / 8));
}

// Stones and grenades thrown from above every prop: they fly, meet the level, roll as bodies and are gone after their time
static void Throw(const import::World &world) {
    CProjectileManager &manager = CProjectileManager::Get();
    CHECK(manager.Setup());
    ZeroRandom rand(3);
    ZeroObject *hand = new ZeroObject;
    int thrown = 0, rolling = 0, wild = 0;
    std::map<uint32_t, float> start;
    for (const import::WorldChunk &chunk : world.chunks) {
        if (chunk.tag != import::WorldTag("PROP") || thrown == 60)
            continue;
        const auto record = test::WorldRecord<import::WLDProp>(chunk);
        ZeroVector4 &place = hand->ChangeLocal().posit___;
        std::memcpy(static_cast<void *>(&place), reinterpret_cast<const char *>(&record.matrix) + 48, 12);
        place.y += 2.0f;
        hand->UpdateWorldMatrix(true);
        const ZeroVector3 way(rand.GetRandCentered() * 8, 2 + rand.GetRandFloat() * 3, rand.GetRandCentered() * 8);
        CProjectile *rock = thrown % 2 ? manager.GrabRock(nullptr, hand, way) : manager.GrabGrenade(nullptr, hand, GRENADE_FRAG);
        manager.Update(0.033f);
        CHECK(manager.ReleaseRock(rock));
        rock->SetDirection(way);
        start[rock->GetID()] = hand->_LocalMtx.posit___.y;
        rock->Release();
        thrown++;
    }
    const auto Bytes = [&](CBitStream &stream, TLoadSavePass pass) {
        manager.LoadSave(&stream, pass);
        return stream.TellBit();
    };
    for (int n = 0; n < 170; n++) {
        manager.Update(0.033f);
        CHavokManager::Get().Update(0.033f);
        if (n != 100)
            continue;
        for (auto it = manager.GetProjectileList().GetHead(); it; it++) {
            rolling += (*it)->_pGrenadeBody != nullptr;
            wild += !(std::isfinite((*it)->GetPos().y) && (*it)->GetPos().y < start[(*it)->GetID()] + 4);
        }
    }
    const int left = manager.GetProjectileList().GetCount();
    std::printf("%-24s %d thrown, %d roll after 3.3 s, %d wild, %d left after 5.6 s\n", level.c_str(), thrown, rolling, wild, left);
    CHECK(!wild && !left && (rolling || !thrown));
    CBitStream first(1 << 20);
    Bytes(first, LSP_SAVE);
    manager.Cleanup();
    delete hand;
}

// The cars of the level: they stand on their wheels, drive, steer and stop; recorded paths are followed to their end
// The vehicles that the level's cores made
static std::vector<CVehicle *> Vehicles() {
    std::vector<CVehicle *> made;
    for (auto *node = CAIManager::Get()._MiscActors.first; node; node = node->next) {
        CCore *core = node->info;
        if (core->_eType != CCore::CT_VEHICLE)
            continue;
        CVehicle *vehicle = core->_pActor->GetVehiclePtr()->GetVehicle();
        CHECK(vehicle->_pAIVehicle == core->_pActor && core->_pActor->_pCore == core);
        core->_pScript->SetActive(true);
        vehicle->SetInvincibility(true);
        made.push_back(vehicle);
    }
    return made;
}

static float Up(CVehicle *vehicle) { return vehicle->_pPhysicalVehicle->GetBodyMatrix().up___.y; }

static void Drive(const std::vector<CVehicle *> &vehicles, const import::WldPak &pak) {
    const auto Go = [&](int steps, CVehicle *who, float throttle, float steer, bool brake) {
        CPhysicalVehicleInput input;
        input.SetThrottle(throttle);
        input.SetSteer(steer);
        input.SetTurbo(true);
        input.SetHandbrake(brake);
        for (int n = 0; n < steps; n++) {
            who->_pPhysicalVehicle->SetInput(input);
            CPropManager::Get().Update(0.033f);
            CPhysicsManager::Get().Update(0.033f);
            CHavokManager::Get().Update(0.033f);
        }
    };
    size_t standing = 0, moved = 0;
    for (CVehicle *v : vehicles) {
        CPhysicalVehicle &car = *v->_pPhysicalVehicle;
        int contacts = 0;
        for (const auto &wheel : car._pVehicleInstance->m_wheelsInfo)
            contacts += wheel.m_contactBody != nullptr;
        const ZeroMatrix start = car.GetBodyMatrix();
        const float upright = Up(v);
        car.UnPin();
        Go(60, v, 1.0f, 0.0f, false);
        const ZeroMatrix straight = car.GetBodyMatrix();
        const float speed = car.GetLinearVelocity().GetLength();
        Go(30, v, 1.0f, 1.0f, false);
        const ZeroMatrix turned = car.GetBodyMatrix();
        Go(90, v, 0.0f, 0.0f, true);
        const float rest = car.GetLinearVelocity().GetLength();
        const ZeroVector4 way = straight.posit___ - start.posit___;
        if (verbose)
            std::printf("  car %08x: %d wheels down, up %.3f, after 2 s %.1f m (ahead %.1f) at %.1f m/s, turned %.2f, up %.3f, at rest %.2f\n",
                static_cast<uint32_t>(v->id.crc), contacts, upright, std::sqrt(way.x * way.x + way.z * way.z),
                way.x * start.front___.x + way.z * start.front___.z, speed,
                straight.front___.x * turned.right___.x + straight.front___.z * turned.right___.z, Up(v), rest);
        standing += contacts >= 3 && upright > 0.95f;
        moved += std::sqrt(way.x * way.x + way.z * way.z) > 1.0f;
        CHECK(std::isfinite(rest) && rest < 0.6f);
    }
    if (vehicles.empty())
        return;
    CHECK(standing + 1 >= vehicles.size());  // one stands on other things
    CHECK(moved * 3 >= vehicles.size() * 2);  // some stand before a wall
    int streams = 0, bad = 0;
    for (const std::string_view name : pak.names()) {
        if (!name.ends_with(".stream"))
            continue;
        const import::WldPak::File *file = pak.findFile(name);
        if (!file) {
            std::printf("  %.*s is not there\n", int(name.size()), name.data());
            continue;
        }
        const auto &temp = *file;
        auto *stream = new CBitStream(static_cast<uint32_t>(temp.data.size()));
        std::memcpy(stream->GetBuffer(), temp.data.data(), temp.data.size());
        // The car that stands next to the start
        ZeroVector3 at;
        {
            CPhysicalVehicleStreamPlayer start(nullptr, "", stream, true);
            start._bOwnStream = false;
            float steer;
            ZeroQuaternion rotation;
            CRC sound;
            CHECK(start.ReadFrame(steer, at, rotation, sound));
            stream->SeekBit(0);
        }
        const auto Away = [&](CVehicle *v) { return v->IsDead() ? 1e9f : (v->GetCurrPosition() - at).GetLengthSq(); };
        CVehicle *v = *std::min_element(vehicles.begin(), vehicles.end(), [&](CVehicle *a, CVehicle *b) { return Away(a) < Away(b); });
        const float away = std::sqrt(Away(v));
        v->SetHidden(false);
        new CPhysicalVehicleStreamPlayer(v->_pPhysicalVehicle, "", stream, true);
        streams++;
        int steps = 0;
        float way = 0, fastest = 0;
        ZeroVector4 last = v->_pPhysicalVehicle->GetBodyMatrix().posit___;
        for (; v->_pPhysicalVehicle->_pController && steps < 20000; steps++) {
            CPropManager::Get().Update(0.033f);
            CHavokManager::Get().Update(0.033f);
            const ZeroVector4 now = v->_pPhysicalVehicle->GetBodyMatrix().posit___, d = now - last;
            const float step = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            if (steps > 2) {
                way += step;
                fastest = std::max(fastest, step / 0.033f);
            }
            last = now;
        }
        bad += steps == 20000 || !steps || !std::isfinite(way);
        if (verbose)
            std::printf("  path %.*s from %.1f m: %.1f s, %.1f m, at most %.1f m/s, up %.3f\n", int(name.size()),
                name.data(), away, steps * 0.033f, way, fastest, Up(v));
    }
    CHECK(!bad);

    // Through a save and back, then all of them destroyed
    const auto Bytes = [&](CBitStream &stream, TLoadSavePass pass) {
        for (CVehicle *v : vehicles)
            v->LoadSave(&stream, pass);
        return stream.TellBit();
    };
    CBitStream first(1 << 20), second(1 << 20);
    const uint32_t bits = Bytes(first, LSP_SAVE);
    first.SeekBit(0);
    CHECK(Bytes(first, LSP_LOAD) == bits);
    CHECK(Bytes(second, LSP_SAVE) == bits && !std::memcmp(first.GetBuffer(), second.GetBuffer(), bits / 8));
    for (CVehicle *v : vehicles) {
        v->SetHidden(false);
        if (!v->IsDead())
            v->Kill();
        CHECK(v->IsDead());
    }
    for (int n = 0; n < 60; n++) {
        CPropManager::Get().Update(0.033f);
        CHavokManager::Get().Update(0.033f);
    }
    // The level can end while a car is on its path (a save is loaded): the car ends the path when it goes itself
    if (vehicles[0]->_pPhysicalVehicle && !vehicles[0]->_pPhysicalVehicle->_pController)
        new CPhysicalVehicleStreamPlayer(vehicles[0]->_pPhysicalVehicle, "", nullptr, false);
    std::printf("%-24s %zu cars, %d recorded paths, %u bits of a car's save\n", level.c_str(), vehicles.size(), streams,
            bits / uint32_t(vehicles.size()));
}

// The helicopter flies to the target, fires, breaks things and leaves; a save in the middle goes on the same way
static void Strike(const std::vector<CVehicle *> &vehicles) {
    CAirstrikeChopper &chopper = CAirstrikeChopper::Get();
    CHECK(chopper.Setup());
    if (!chopper._bSetup)
        return;
    CCore *leader = new CVehicleCore;
    leader->_pActor = vehicles.empty() ? nullptr : vehicles[0]->_pAIVehicle;
    leader->_cFaction = CRC("US");
    chopper.AddAirstrikes(CRC("US"), 1, true);
    CPropManager &props = CPropManager::Get();
    const auto Step = [&] {
        props.Update(0.033f);
        CPhysicsManager::Get().Update(0.033f);
        CHavokManager::Get().Update(0.033f);
    };
    const ZeroVector3 origin = chopper._vOrigin;
    const ZeroVector3 target(origin.x + 30.0f, origin.y - 20.0f, origin.z + 10.0f);
    CHECK(chopper.GetNumAirstrikes(CRC("US")) == 1);
    CHECK(chopper.StartAirstrike(target, leader));
    CHECK(!chopper.StartAirstrike(target, leader) && !chopper.GetNumAirstrikes(CRC("US")));
    std::string states;
    float fired = 0, nearest = 1e9f;
    int steps = 0, saved = 0, props_hit = 0;
    for (; chopper.IsAirstriking() && steps < 6000; steps++) {
        if (states.empty() || states.back() != char('0' + chopper._State))
            states += char('0' + chopper._State);
        Step();
        fired += chopper._bWasFiring ? 0.033f : 0;
        const ZeroVector4 &gun = chopper._pGun->_WorldMtx.posit___;
        props_hit = std::max(props_hit, chopper._totalKillProps);
        nearest = std::min(nearest, ZeroVector3(gun.x - target.x, 0, gun.z - target.z).GetLength());
        if (chopper._State == STATE_LOOP && fired > 3 && !saved) {
            CBitStream first(1 << 16), second(1 << 16);
            chopper.LoadSave(&first, LSP_SAVE);
            saved = int(first.TellBit());
            first.SeekBit(0);
            chopper.AirstrikeInventories.RemoveAll();  // the game empties the lists with the old level
            chopper._KillProps.RemoveAll();
            if (chopper._pWind)
                chopper._pWind->Release();
            chopper.LoadSave(&first, LSP_LOAD);
            chopper.LoadSave(&second, LSP_SAVE);
            CHECK(!std::memcmp(first.GetBuffer(), second.GetBuffer(), size_t(saved) / 8));
        }
    }
    std::printf("%-24s air strike: states %s, %.1f s, fires %.1f s, gun %.1f m from the target, %d props hit, save of %d bits\n",
            level.c_str(), states.c_str(), steps * 0.033, fired, nearest, props_hit, saved);
    CHECK(states == "12345" && fired > 7 && nearest < 60 && saved);
    chopper.Cleanup();
}

int main(int argc, char **argv) {
    const char *install = std::getenv("FSW_TEST_TH_INSTALL");
    if (!install) {
        std::puts("skipped: FSW_TEST_TH_INSTALL is not set");
        return 77;
    }
    verbose = argc > 1;
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    const std::filesystem::path folder(install);
    test::LevelSetup setup;
    std::string error;
    CHECK(setup.Begin(folder, error));
    bool first = true;
    for (const auto &path : test::InstalledLevels(folder)) {
        level = path.stem().string();
        if (argc > 1 && level != argv[1])
            continue;
        const uint32_t before = ZeroObject::GetGlobalCount();
        const auto start = std::chrono::steady_clock::now();
        if (!setup.Load(path, error)) {
            std::printf("%s: %s\n", level.c_str(), error.c_str());
            return 1;
        }
        if (argc > 2) {
            CHECK(!test::CompareLevel(argv[2], 1e-3f, 12));
            if (argc > 3) {
                CHavokManager::Get().InitLoaded();
                CHECK(!test::CompareLevel(argv[3], argc > 4 ? strtof(argv[4], nullptr) : 0.02f, 12));
            }
            setup.Unload();
            break;
        }
        const double load = Since(start);
        const import::World &world = setup.world;
        CPropManager &props = CPropManager::Get();

        std::map<uint32_t, int> records;
        std::set<uint32_t> propNames, animNames, statics;
        int wrong = 0;
        for (const import::WorldChunk &chunk : world.chunks) {
            records[chunk.tag]++;
            if (chunk.tag == import::WorldTag("PROP") || chunk.tag == import::WorldTag("SWPN")) {
                const auto record = test::WorldRecord<import::WLDProp>(chunk);
                propNames.insert(record.name);
                const CProp *prop = props.FindProp(CRC(static_cast<int>(record.name)));
                if (!prop || !SamePlace(prop->GetLocalMatrix(), record.matrix)) {
                    if (!wrong++)
                        std::printf("%s: prop %08x mesh %08x %s\n", level.c_str(), record.name, record.mesh,
                                prop ? "stands elsewhere" : "is missing");
                }
            } else if (chunk.tag == import::WorldTag("APRP")) {
                const auto record = test::WorldRecord<import::WLDAnimProp>(chunk);
                animNames.insert(record.name);
                wrong += !props.FindAnimProp(CRC(static_cast<int>(record.name)));
            }
        }
        for (uint32_t i = 0; i < GetPAK()->count(import::STATIC_PROP_DESCRIPTOR); i++) {
            import::StaticPropDescriptor record;
            std::memcpy(static_cast<void *>(&record), GetPAK()->record(import::STATIC_PROP_DESCRIPTOR, i).data(), sizeof record);
            statics.insert(record.name);
        }
        CHECK(!wrong);
        std::printf("%-24s %5.0f ms; %u objects; props %u of %zu, anim props %u of %zu, static %u of "
                    "%zu, degradable %u, bodies %u\n", level.c_str(), load, ZeroObject::GetGlobalCount() - before,
                props._kProps.GetCount(), propNames.size(), props._kAnimProps.GetCount(), animNames.size(),
                props._kStaticProps.GetCount(), statics.size(), props._kDegradables.GetCount(),
                CHavokManager::Get()._kAllBodies.GetCount());
        if (argc > 1)
            for (const auto &[tag, count] : records)
                std::printf("    %c%c%c%c %d\n", tag >> 24, tag >> 16 & 255, tag >> 8 & 255, tag & 255, count);
        CHECK(props._kProps.GetCount() == propNames.size() + records[import::WorldTag("VHCL")]);
        CHECK(props._kAnimProps.GetCount() == animNames.size());
        CHECK(props._kStaticProps.GetCount() == statics.size());
        size_t clips = 0;
        Animations(clips);
        const std::vector<CVehicle *> vehicles = Vehicles();
        CHECK(int(vehicles.size()) == records[import::WorldTag("VHCL")]);
        double step = 0;
        Run(step);
        Drive(vehicles, *GetPAK());
        Strike(vehicles);
        const auto Splinters = [] { return uint32_t(CPhysicsManager::Get()._pPhysWorld->_MGList.GetCount()); };
        Throw(world);
        const uint32_t panes = Splinters();  // of glass; nobody updates them here
        std::printf("%-24s %zu clips; a step of props and physics %.2f ms\n", level.c_str(), clips, step);
        setup.Unload();
        // One object of the first level belongs to a manager that stays
        // and the sound engine keeps the source of every broken pane
        const int left = int(ZeroObject::GetGlobalCount() - before) - (first ? 1 : 0);
        const bool clean = left >= 0 && left <= int(panes);
        if (!clean)
            std::printf("%-24s %d objects left\n", level.c_str(), left);
        CHECK(clean);
        first = false;
    }
    std::printf("%d failures\n", failures);
    return failures != 0;
}
