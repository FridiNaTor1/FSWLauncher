#include "main/wld.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <sstream>
#include <iomanip>

#include "interface/crc.h"

namespace fsw {

uint32_t WldRecord::U32(size_t off) const {
    if (off > size || size - off < 4) return 0;
    uint32_t v;
    std::memcpy(&v, data + off, 4);
    return v;
}

float WldRecord::F32(size_t off) const {
    const uint32_t u = U32(off);
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

scene::Mat4 WldRecord::Matrix(size_t off) const {
    float f[16] = {};
    for (int i = 0; i < 16; ++i) f[i] = F32(off + size_t(i) * 4);
    return scene::Mat4::FromFloats(f);
}

// GameSimWorld::LoadAll 0x1698b0: the remaining size starts at the file size - 8, each name takes its length + 1,
// then 4 more; records are read while it stays above 0.
bool ParseWld(const uint8_t* data, size_t size, WldFile* out) {
    *out = WldFile{};
    auto u32 = [&](size_t off, uint32_t* v) {
        if (off > size || size - off < 4) return false;
        std::memcpy(v, data + off, 4);
        return true;
    };
    uint32_t count = 0;
    if (!u32(0, &out->version) || !u32(4, &count)) {
        out->error = "world file too short";
        return false;
    }
    size_t p = 8;
    for (uint32_t i = 0; i < count; ++i) {
        const void* nul = p < size ? std::memchr(data + p, 0, size - p) : nullptr;
        if (!nul) {
            out->error = "world file name list runs past the end";
            return false;
        }
        const size_t n = size_t(static_cast<const uint8_t*>(nul) - (data + p));
        out->names.emplace_back(reinterpret_cast<const char*>(data + p), n);
        p += n + 1;
    }
    if (size - p < 4) {
        out->error = "world file truncated after name list";
        return false;
    }
    p += 4;
    while (p < size) {
        WldRecord r;
        uint32_t len = 0;
        if (size - p < 8 || !u32(p, &r.tag) || !u32(p + 4, &len) || len > size - p - 8) {
            out->error = "world record runs past the end";
            return false;
        }
        r.data = data + p + 8;
        r.size = len;
        out->records.push_back(r);
        p += size_t(8) + len;
    }
    return true;
}

void DecodeLevel(const WldFile& f, game::LevelData* out) {
    using game::LevelEntry;
    out->names = f.names;
    for (const auto& name : f.names) CalcStrCRC(name.c_str());
    out->occluders.clear();
    out->entries.clear(), out->worlds.clear(), out->blocks.clear(), out->props.clear();
    out->soldiers.clear(), out->civilians.clear(), out->weapons.clear(), out->spawns.clear(), out->paths.clear();
    out->ambientSounds.clear();
    out->musicCue = 0;
    out->winds.clear(), out->emitters.clear(), out->lights.clear();
    out->particles.clear(), out->vehicleMoves.clear(), out->vehicleEffects.clear();
    out->vehicleBMPs.clear();
    out->actorMoves.clear(), out->noGo.clear();
    out->reports.clear();
    out->overallDescription = 0;
    out->objectives.clear(), out->resumeCinemas.clear();
    out->stationaryWeapons.clear();
    out->occlusionColour = 0xff000000;
    out->flags.clear();
    out->cellEdges.clear();
    out->animationActivations.clear();
    out->physicsActivations.clear();
    out->scriptedFlights.clear(), out->vehicleDestructions.clear(), out->vehicleChanges.clear();
    out->triggeredCinemas.clear(), out->wins.clear(), out->losses.clear(), out->permanentTriggers.clear();
    out->savePoints.clear();
    out->strikeCursors.clear();
    out->animatedProps.clear(), out->recon.clear();
    out->detectedTriggers.clear();
    out->bulletTriggers.clear();
    out->stressTriggers.clear();
    out->engagedTriggers.clear();
    out->coverTriggers.clear();
    out->seeTriggers.clear();
    out->explosionTriggers.clear();
    out->timerTriggers.clear(), out->proximityTriggers.clear();
    out->manualTriggers.clear(), out->triggerBoxes.clear(), out->vehicles.clear();
    for (const WldRecord& r : f.records) {
        LevelEntry e;
        e.tag = r.tag;
        switch (r.tag) {
        case FourCC("WRLD"):
            e.kind = LevelEntry::World, e.index = int(out->worlds.size());
            out->worlds.push_back({r.U32(4), r.U32(8)});
            break;
        case FourCC("BLCK"):
            e.kind = LevelEntry::Block, e.index = int(out->blocks.size());
            out->blocks.push_back({r.U32(0), r.F32(4)});
            break;
        case FourCC("PROP"): {
            e.kind = LevelEntry::Prop, e.index = int(out->props.size());
            game::LevelProp p;
            p.matrix = r.Matrix(0), p.nameCrc = r.U32(0x40), p.meshCrc = r.U32(0x44), p.value = r.F32(0x54);
            p.cellPrototype = r.S32(0x48);
            p.healthPercent = r.F32(0x4c);
            p.degradable = r.U8(0x58) != 0;
            p.ownGroup = r.U8(0x59) != 0;
            p.pinned = r.U8(0x5a) != 0;
            p.removeCellOnBreak = (r.U8(0x5c) & 1) != 0;
            p.hasActor = r.U8(0x5b) != 0;
            out->props.push_back(p);
            break;
        }
        case FourCC("SLDR"): {
            e.kind = LevelEntry::Soldier, e.index = int(out->soldiers.size());
            game::LevelCharacter c;
            c.matrix = r.Matrix(0), c.nameCrc = r.U32(0x40), c.meshCrc = r.U32(0x44), c.headCrc = r.U32(0x48);
            c.flags = r.U32(0x50), c.side = r.U32(0x54), c.role = r.U32(0x58), c.scriptCrc = r.U32(0x5c);
            // Soldier setup copies the record's high six flags into actor bits 20 through 25 in reverse order.
            for (unsigned bit = 0; bit < 6; ++bit)
                c.soldierAIFlags |= uint64_t((c.flags >> (31 - bit)) & 1u) << (20 + bit);
            c.weaponCrc = r.U32(0x60), c.clips = r.S32(0x64), c.grenadeCrc = r.U32(0x68), c.grenades = r.S32(0x6c);
            if (r.size >= 0x7c) {
                c.baseHitProbability = r.F32(0x74);
                c.baseDamageProbability = r.F32(0x78);
            }
            c.attackScoreModifier = r.F32(0x7c);
            c.coverModifiers.underFire = {r.F32(0x80), r.F32(0x84), r.F32(0x88)};
            c.coverModifiers.engaged = {r.F32(0x8c), r.F32(0x90), r.F32(0x94)};
            c.active = r.U8(0x98) != 0;
            for (size_t k = 0xa0; k < r.size && r.data[k]; ++k) c.humanName += char(r.data[k]);
            out->soldiers.push_back(c);
            break;
        }
        case FourCC("CIVL"): {
            e.kind = LevelEntry::Civilian, e.index = int(out->civilians.size());
            game::LevelCharacter c;
            c.matrix = r.Matrix(0), c.nameCrc = r.U32(0x40), c.meshCrc = r.U32(0x44), c.headCrc = r.U32(0x48);
            c.scriptCrc = r.U32(0x50);  // (CCivilian::InitInstance: SetAnimHead(+0x48))
            c.side = r.U16(0x4c);       // (CAISoldier::Setup(0, +0x4c))
            c.active = r.U8(0x54) != 0;
            out->civilians.push_back(c);
            break;
        }
        case FourCC("OCCC"):
            if (r.size >= 4) {
                e.kind = LevelEntry::OcclusionColour;
                out->occlusionColour = r.U32(0);
            }
            break;
        case FourCC("SWPN"): {  // CStationaryWeapon::InitInstance 0x13a2c8
            if (r.size < 0x60 || !(r.F32(0x50) > 0) || !std::isfinite(r.F32(0x50))) break;
            e.kind = LevelEntry::StationaryWeapon;
            e.index = int(out->stationaryWeapons.size());
            out->stationaryWeapons.push_back({r.Matrix(0), r.U32(0x44),
                {r.U32(0x40), r.U32(0x48), r.F32(0x50), r.F32(0x54), r.F32(0x58)}});
            break;
        }
        case FourCC("FLAG"): {  // 0x157418 reads matrix rows 3 and 0.
            if (r.size < 0x48) break;
            const int type = r.U8(0x40);
            if (type != 0 && type != 2 && type != 3 && type != 4) break;
            const bool banner = type >= 3, narrow = type == 2 || type == 4;
            const int width = narrow ? 2 : 6;
            e.kind = LevelEntry::Flag;
            e.index = int(out->flags.size());
            out->flags.push_back({r.Matrix(0).Translation(), {r.F32(0), r.F32(4), r.F32(8)},
                                  banner ? width : 8, banner ? 8 : width, narrow ? .3f : .25f,
                                  banner, r.U32(0x44)});
            break;
        }
        case FourCC("WEPN"): {
            e.kind = LevelEntry::Weapon, e.index = int(out->weapons.size());
            game::LevelWeapon wp;
            wp.typeCrc = r.U32(0), wp.meshCrc = r.U32(4), wp.rate = r.F32(8);
            wp.coverDamageScale = r.F32(0xc), wp.hitProbabilityScale = r.F32(0x10), wp.v14 = r.U32(0x14);
            out->weapons.push_back(wp);
            break;
        }
        case FourCC("SPWN"):
            e.kind = LevelEntry::Spawn, e.index = int(out->spawns.size());
            out->spawns.push_back({r.Matrix(0), r.U32(0x40)});
            break;
        case FourCC("TRIG"):
            // CManualTriggerParser::Parse 0x2f5ff8 reads one byte at +0x24.
            if (r.size > 0x24 && r.U32(0) == 0xe18c643e && r.U32(4)) {
                e.kind = LevelEntry::ManualTrigger;
                e.index = int(out->manualTriggers.size());
                out->manualTriggers.push_back({r.U32(4), r.data[0x24] != 0});
            } else if (r.size >= 0x20 && r.U32(0) == 0x5ab44811 && r.U32(4)) {
                // CTimerTriggerParser 0x2f5d28
                out->timerTriggers.push_back({r.U32(4), r.F32(0x18), r.U32(0x1c) != 0});
            } else if (r.size >= 0xc && r.U32(0) == CalcStrCRC("Detected") && r.U32(4)) {
                out->detectedTriggers.push_back({r.U32(4), r.U32(8)});
            } else if (r.size >= 0x18 && r.U32(0) == CalcStrCRC("Bullet") && r.U32(4)) {
                // CBulletTriggerParser::Parse 0x2f5e70 always selects type 1.
                const auto side = r.U32(12);
                const int mask = side == CalcStrCRC("TF_SOLDIERS") ? 1 : side == CalcStrCRC("TF_OPFORS") ? 2 : 4;
                out->bulletTriggers.push_back({r.U32(4), r.U32(8), mask, 1, r.F32(0x14)});
            } else if (r.size >= 0x14 && r.U32(0) == CalcStrCRC("StressLevel") && r.U32(4)) {
                // CStressLevelTriggerParser::Parse 0x2f5a80.
                out->stressTriggers.push_back({r.U32(4), r.U32(8), r.F32(0x10)});
            } else if (r.size >= 0x10 && r.U32(0) == CalcStrCRC("Engaged") && r.U32(4)) {
                // CEngagedTriggerParser::Parse 0x2f62c0.
                out->engagedTriggers.push_back({r.U32(4), r.U32(8), r.U32(0xc)});
            } else if (r.size >= 0x24 && r.U32(0) == CalcStrCRC("Cover") && r.U32(4)) {
                // CCoverTriggerParser::Parse 0x2f5f88.
                out->coverTriggers.push_back({r.U32(4), r.U32(8), r.F32(0x20)});
            } else if (r.size >= 0x10 && r.U32(0) == CalcStrCRC("See") && r.U32(4)) {
                // CTriggerParser::Parse 0x2f4c38, CSeeTriggerParser::Parse 0x2f5ab8.
                out->seeTriggers.push_back({r.U32(4), r.U32(8), r.U32(12)});
            } else if (r.size >= 0x18 && r.U32(0) == 0x0cc3fbf5 && r.U32(4)) {
                // CProxTriggerParser 0x2f5618
                out->proximityTriggers.push_back({r.U32(4), r.U32(8), r.U32(12), r.F32(0x14)});
            } else if (r.size >= 0x18 && r.U32(0) == 0x219c4693 && r.U32(4)) {
                // CExplosionTriggerParser 0x2f61a8 / 0x2f6030.
                int type = -1;
                switch (r.U32(12)) {
                case 0x73ed3e51: type = 0; break;
                case 0x6374e0f7: type = 2; break;
                case 0x61a2117b: type = 4; break;
                case 0x42fdc55d: type = 5; break;
                case 0x92734d56: type = 7; break;
                }
                out->explosionTriggers.push_back({r.U32(4), r.U32(8), r.F32(0x14), type});
            }
            break;
        case FourCC("BTRG"):
            if (r.size >= 0x54) {
                // GameSimWorld::LoadAll 0x1698b0 compares the first four
                // characters without regard to case. Y is the box top.
                const char* name = InvertCRC(r.U32(0x40));
                if (name && (name[0] == 'O' || name[0] == 'o') &&
                    (name[1] == 'C' || name[1] == 'c') && (name[2] == 'C' || name[2] == 'c') && name[3] == '_') {
                    auto matrix = r.Matrix(0);
                    matrix.m[3][1] *= 0.5f;
                    const scene::Vec3 half{r.F32(0x48), matrix.m[3][1], r.F32(0x4c)};
                    out->occluders.push_back({matrix, half, std::sqrt(scene::Dot(half, half))});
                    break;
                }
                e.kind = LevelEntry::TriggerBox;
                e.index = int(out->triggerBoxes.size());
                out->triggerBoxes.push_back({r.Matrix(0), r.U32(0x40), r.U32(0x50), r.F32(0x48), r.F32(0x4c)});
            }
            break;
        case FourCC("MPAT"): {
            e.kind = LevelEntry::Path, e.index = int(out->paths.size());
            game::LevelPath p;
            p.nameCrc = r.U32(0);
            const int n = r.S32(4), links = r.S32(8);
            size_t off = 0xc;
            for (int i = 0; i < n && off + 0x40 <= r.size; ++i, off += 0x40) p.waypoints.push_back(r.Matrix(off));
            for (int i = 0; i < links && off + 8 <= r.size; ++i, off += 8) p.links.emplace_back(r.S32(off), r.S32(off + 4));
            out->paths.push_back(std::move(p));
            break;
        }
        case FourCC("IMUS"):
            if (r.size >= 4) {
                e.kind = LevelEntry::Music;
                out->musicCue = r.U32(0);
            }
            break;
        case FourCC("SND3"):
            if (r.size >= 0x5c) {
                // CPositionedAmbientSound::ParseAndCreate 0x15f3a0. Repeated cue IDs have independent timers.
                const auto cue = r.U32(0x40);
                const char* name = InvertCRC(cue);
                const bool complex = name && std::strlen(name) >= 17 &&
                    CalcLowerCRC(name, size_t(17), 0) == CalcLowerCRC("Complex_ambient::");
                e.kind = LevelEntry::AmbientSound;
                e.index = int(out->ambientSounds.size());
                out->ambientSounds.push_back({r.Matrix(0).Translation(), cue, r.F32(0x44), r.F32(0x48),
                    r.F32(0x4c), r.F32(0x50), r.F32(0x54), bool(r.U8(0x58)), bool(r.U8(0x59)),
                    bool(r.U8(0x5a)), bool(r.U8(0x5b)), r.U8(0x58) && complex});
            }
            break;
        case FourCC("WIND"):
            e.kind = LevelEntry::Wind, e.index = int(out->winds.size());
            out->winds.push_back(r.S32(0));
            break;
        case FourCC("LGHT"): {
            // GameSimWorld::LoadAll: position +0, colour bytes +0xc..+0xf (b g r a), radius +0x10, animation +0x14,
            // the second colour +0x18..+0x1b
            e.kind = LevelEntry::Light, e.index = int(out->lights.size());
            game::LevelLight l;
            l.pos = {r.F32(0), r.F32(4), r.F32(8)};
            auto byte = [&r](size_t off) { return off < r.size ? float(r.data[off]) * 0.003921569f : 0.0f; };
            l.colour[0] = byte(0xe), l.colour[1] = byte(0xd), l.colour[2] = byte(0xc), l.colour[3] = byte(0xf);
            l.colour2[0] = byte(0x1a), l.colour2[1] = byte(0x19), l.colour2[2] = byte(0x18), l.colour2[3] = byte(0x1b);
            l.radius = r.F32(0x10);
            l.anim = r.S32(0x14);
            out->lights.push_back(l);
            break;
        }
        case FourCC("PRTC"):
            if (r.size >= 0x54) {
                e.kind = LevelEntry::Particle, e.index = int(out->particles.size());
                out->particles.push_back({r.Matrix(0), r.U32(0x40), r.S32(0x44), r.F32(0x48),
                                          r.F32(0x4c), r.U32(0x50)});
            }
            break;
        case FourCC("EMT2"): {
            e.kind = LevelEntry::Emitter, e.index = int(out->emitters.size());
            game::LevelEmitter em;
            em.transform = r.Matrix(0);
            em.nameCrc = r.U32(0x40), em.type = r.U32(0x44);
            for (int i = 0; i < 3; ++i) em.dims[i] = r.F32(0x48 + size_t(i) * 4);
            em.scale = r.F32(0x54);
            if (r.size >= 0x158) {
                const char* names = reinterpret_cast<const char*>(r.data + 0x58);
                em.meshes.assign(names, strnlen(names, 0x100));
            }
            em.count = r.S32(0x158), em.interval = r.F32(0x15c);
            for (int i = 0; i < 4; ++i) em.rgba[i] = r.F32(0x160 + size_t(i) * 4);
            out->emitters.push_back(std::move(em));
            break;
        }
        case FourCC("BEHV"): {
            std::string text(reinterpret_cast<const char*>(r.data), r.size);
            // CBehaviorFactory::CreateScript 0x2ec728 returns null on
            // an unregistered descriptor CRC. PAL has no Cnone factory.
            if (text.starts_with("[CnoneDescriptor]")) {
                e.kind = LevelEntry::NoBehavior;
                break;
            }
            // BEHV references may precede the matching TRIG.
            const auto termFor = [&](uint32_t name, int flags) {
                game::LevelTriggerTerm term{name, uint8_t(flags)};
                for (const auto& record : f.records)
                    if (record.tag == FourCC("TRIG") && record.U32(0) == 0xef54f336 && record.U32(4) == name) {
                        term.downTarget = record.U32(8);
                        break;
                    }
                return term;
            };
            const bool cinema = text.starts_with("[CActivateCinematicDescriptor]");
            const bool loss = text.starts_with("[CLoseBehaviorDescriptor]");
            const bool station = text.starts_with("[CActivateCasevacDescriptor]");
            const bool save = text.starts_with("[CActivateSaveDescriptor]");
            const bool win = text.starts_with("[CWinBehaviorDescriptor]");
            const bool permanent = text.starts_with("[CPermanentTriggerDescriptor]");
            const bool report = text.starts_with("[CActivateReportDescriptor]");
            const bool objective = text.starts_with("[CActivateObjectiveDescriptor]");
            const bool resume = text.starts_with("[CResumeCinematicDescriptor]");
            const bool animation = text.starts_with("[CActivateAnimPropDescriptor]");
            const bool physics = text.starts_with("[CActivatePhysicsDescriptor]");
            const bool flight = text.starts_with("[CActivateExplosionDescriptor]");
            const bool switchVehicle = text.starts_with("[CVehicleChangeDescriptor]");
            const bool wreck = text.starts_with("[CVehicleBlowUpDescriptor]");
            const bool strike = text.starts_with("[CActivateStrikeCursorDescriptor]");
            const bool edge = text.starts_with("[CActivateCellEdgeDescriptor]");
            if (animation || physics || edge || station || save || strike || switchVehicle || flight || wreck || report || objective || resume || permanent || loss || win || cinema ||
                text.starts_with("[CActivateCursorDescriptor]")) {
                // CActivateCursor::ParseLine 0x2d5100. Keep quoted fields
                // intact, including empty cinematic names.
                for (auto& c : text)
                    if (!c || c == '=') c = ' ';
                std::istringstream fields(text);
                std::string key, value, type;
                game::LevelCellEdge wall;
                game::LevelNoGo zone;
                game::LevelSavePoint point;
                game::LevelCasevac aid;
                game::LevelTriggeredCinema scene;
                game::LevelAnimationActivation clipActivation;
                game::LevelPhysicsActivation activation;
                game::LevelScriptedFlight path;
                game::LevelVehicleBlowUp vehicle;
                uint32_t newScript = 0;
                bool immediate = false, useCinematic = false;
                game::LevelReport radio;
                game::LevelObjective goal;
                game::LevelPermanentTrigger setter;
                bool bravo = false, cursor = false, useActor = false, repeat = false;
                uint32_t actorBox = 0, nextLevel = 0;
                bool overall = false;
                bool active = false, conditional = false, valid = true;
                fields >> key;
                while (fields >> key && key != "/end" && fields >> std::quoted(value)) {
                    if (key == "active") active = value == "1";
                    else if (key == "UseTriggerList" || (wreck && key == "UseTrigger")) conditional = value == "1";
                    else if (animation && key == "AnimProp") clipActivation.prop = CalcStrCRC(value.c_str());
                    else if (animation && key == "HiddenFromStart") clipActivation.hidden = value == "1";
                    else if (physics && key == "PropName") activation.prop = CalcStrCRC(value.c_str());
                    else if (physics && key == "Doors") activation.doors = value == "1";
                    else if (physics && key == "Force") {
                        std::istringstream number(value);
                        if (!(number >> activation.force) || !std::isfinite(activation.force)) valid = false;
                    }
                    else if (flight && key == "StartPosition" && value != "<None>") path.start = CalcStrCRC(value.c_str());
                    else if (flight && key == "Position" && value != "<None>") path.end = CalcStrCRC(value.c_str());
                    else if (edge && key == "Point" && !value.empty() && value != "<None>") wall.point = CalcStrCRC(value.c_str());
                    else if (edge && key == "Block") wall.block = value == "1";
                    else if (flight && key == "NumExplosions") {
                        std::istringstream number(value);
                        // GetInt 0x2d5b20 reads the integer prefix of e.g. 5.000000.
                        if (!(number >> path.count)) valid = false;
                    }
                    else if (flight && key == "TimeBetweenExplosions") {
                        std::istringstream number(value);
                        if (!(number >> path.interval) || !std::isfinite(path.interval)) valid = false;
                    }
                    else if (flight && key == "Randomize") path.randomized = value == "1";
                    else if (flight && key == "Invisible") path.invisible = value == "1";
                    else if (switchVehicle && key == "NewScript" && value != "<None>") newScript = CalcStrCRC(value.c_str());
                    else if ((wreck || switchVehicle) && key == "Unit") vehicle.unit = CalcStrCRC(value.c_str());
                    else if (wreck && key == "MeshName" && value != "none") vehicle.wreck = CalcStrCRC(value.c_str());
                    else if (wreck && key == "ParticleName" && value != "none") vehicle.particles = CalcStrCRC(value.c_str());
                    else if (wreck && key == "ExplosionSound" && value != "none") vehicle.sound = CalcStrCRC(value.c_str());
                    // CActivateCinematic::ParseLine 0x2d44c8. Direct and
                    // cursor scenes rooted on the team entering this box.
                    else if (station && key == "CasevacTrigger" && value != "<None>" && !value.empty())
                        aid.box = CalcStrCRC(value.c_str());
                    else if (station && key == "Medic" && value != "<None>" && !value.empty())
                        aid.medic = CalcStrID(value.c_str());
                    else if (station && key == "AutoHeal") aid.autoHeal = value == "1";
                    else if (station && key == "AutoRefill") aid.autoRefill = value == "1";
                    else if (station && key == "AmmoBox") aid.ammoBox = CalcStrCRC((value + "_inst").c_str());
                    else if (station && key == "AmmoCount") {
                        std::istringstream number(value);
                        number >> aid.ammoCount;
                    }
                    else if (station && key == "UnregisterTrigger" && value != "<None>" && !value.empty())
                        aid.disable = termFor(CalcStrCRC(value.c_str()), 0);
                    else if (save && key == "SaveTrigger" && value != "<None>") point.box = CalcStrCRC(value.c_str());
                    else if (save && key == "UnregisterTrigger" && value != "<None>") point.disable = termFor(CalcStrCRC(value.c_str()), 0);
                    else if (save && key == "Name") point.label = value;
                    else if (save && key == "Easy") point.easy = value == "1";
                    else if (save && key == "Hard") point.hard = value == "1";
                    else if (permanent && key == "Easy") setter.easy = value == "1";
                    else if (permanent && key == "Hard") setter.hard = value == "1";
                    else if (save && key == "Cheat") point.cheat = value == "1";
                    else if (permanent && key == "Cheat") setter.cheat = value == "1";
                    else if (key == "name") {
                        scene.name = CalcStrCRC(value.c_str());
                        overall = objective && value.size() >= 4 && CalcLowerCRC(value.data(), 4, 0) == CalcLowerCRC("OVR_");
                    }
                    else if (report && key == "reportCRC") radio.report = CalcStrCRC(value.c_str());
                    else if (report && key == "reminderCRC") radio.reminder = CalcStrCRC(value.c_str());
                    else if (key == "Objective") goal.locator = CalcStrCRC(value.c_str());
                    else if (key == "Description") goal.description = CalcStrCRC(value.c_str());
                    else if (key == "ShortDescription") goal.brief = CalcStrCRC(value.c_str());
                    else if (key == "tObjectiveState" && value != "<None>") goal.state = CalcStrCRC(value.c_str());
                    else if (key == "DisableAllPrevious") goal.exclusive = value == "1";
                    else if (key == "bLoadSaveAfter") scene.saveAfter = value == "1";
                    else if (key == "ManualTrigger" && value != "<None>") setter.target = CalcStrCRC(value.c_str());
                    else if (key == "Update") setter.update = value == "1";
                    else if (key == "Set") setter.value = value == "1";
                    else if (key == "TimedReactivate" && cinema) scene.timedReactivate = value == "1";
                    else if (key == "ReactivateTime" && cinema) {
                        std::istringstream number(value);
                        if (!(number >> scene.reactivateTime) || scene.reactivateTime < 0 ||
                            !std::isfinite(scene.reactivateTime)) valid = false;
                    }
                    else if (key == "KillTrigger" && cinema && value != "<None>" && !value.empty())
                        scene.kill = termFor(CalcStrCRC(value.c_str()), 0);
                    else if (key == "Reactivate" || key == "TimedReactivate") repeat |= value == "1";
                    else if (loss && key == "PlayImmediately") immediate = value == "1";
                    else if (loss && key == "UseCinematic") useCinematic = value == "1";
                    else if ((loss && key == "Delay") || key == "TimeDelay" || key == "fTimeDelay" || (switchVehicle && key == "ChangeDelay")) {
                        std::istringstream number(value);
                        if (!(number >> scene.delay) || scene.delay < 0 || !std::isfinite(scene.delay)) valid = false;
                    }
                    else if (key == "crcRootSoldier" && value != "<None>" && !value.empty())
                        scene.root = CalcStrID(value.c_str());
                    else if (key == "bCursorBox") cursor = value == "1";
                    else if (key == "CursorBox" && value != "<None>") scene.box = CalcStrCRC(value.c_str());
                    else if (key == "cinematicCRC" && !value.empty()) scene.cinematic = CalcStrCRC(value.c_str());
                    else if (key == "bBravoCinematic") bravo = value == "1";
                    else if (key == "crcBravoCinematic" && !value.empty() && value != "<None>")
                        scene.bravoCinematic = CalcStrCRC(value.c_str());
                    else if (key == "bUseTriggerGuy") useActor = value == "1";
                    else if (key == "TriggerGuy" && value != "<None>") actorBox = CalcStrCRC(value.c_str());
                    else if (key == "bEventCinematic") scene.event = value == "1";
                    else if (key == "bCinematicMode") scene.mode = value == "1";
                    else if (key == "bResetPos") scene.reset = value == "1";
                    else if (key == "tEndTrigger" && value != "<None>") scene.end = CalcStrCRC(value.c_str());
                    else if (key == "PauseTrigger" && value != "<None>") scene.pause = CalcStrCRC(value.c_str());
                    else if (key == "NextLevel" && !value.empty()) nextLevel = CalcStrCRC(value.c_str());
                    else if (key == "Type") type = value;
                    else if (strike && key == "TargetZoneTrigger" && value != "<None>") zone.area = CalcStrCRC(value.c_str());
                    else if (key == "Area") zone.area = CalcStrCRC(value.c_str());
                    else if (key == "Cinematic" && !value.empty()) zone.cinematic = CalcStrCRC(value.c_str());
                    else if (key == "EventCinematic") zone.eventCinematic = value == "1";
                    else if (key == "HideTrigger" && value != "<None>") zone.hide = termFor(CalcStrCRC(value.c_str()), 0);
                    else if (key == "trigger" || (report && key == "Trigger")) {
                        int flags;
                        if (!(fields >> flags) || flags < 0 || flags > 7 || (!zone.triggers.empty() && !(flags & 6))) {
                            valid = false;
                            break;
                        }
                        zone.triggers.push_back(termFor(CalcStrCRC(value.c_str()), flags));
                    }
                }
                if (edge) {  // CActivateCellEdge::ParseLine 0x2d3018
                    if (valid && active && scene.name && wall.point && (!conditional || !zone.triggers.empty())) {
                        wall.name = scene.name;
                        if (conditional) wall.triggers = std::move(zone.triggers);
                        out->cellEdges.push_back(std::move(wall));
                    }
                    break;
                }
                if (station) {  // CActivateCasevac::ParseLine 0x2d2aa8
                    if (valid && active && aid.box && (!conditional || !zone.triggers.empty())) {
                        if (conditional) aid.triggers = std::move(zone.triggers);
                        out->stations.push_back(std::move(aid));
                    }
                    break;
                }
                // CActivateSave::ParseLine 0x2d7330. Name is the displayed
                // report name, separate from the behavior's lowercase name.
                if (save) {
                    if (valid && (active || scene.name) && point.box && !point.label.empty() && (!conditional || !zone.triggers.empty())) {
                        point.name = scene.name;
                        point.active = active;
                        if (conditional) point.triggers = std::move(zone.triggers);
                        out->savePoints.push_back(std::move(point));
                    }
                    break;
                }
                if (strike) {  // CActivateStrikeCursor::ParseLine 0x2d78c0
                    if (!conditional) zone.triggers.clear();
                    if (valid && active && zone.area && setter.target && (!conditional || !zone.triggers.empty()))
                        out->strikeCursors.push_back({zone.area, setter.target, std::move(zone.triggers)});
                    break;
                }
                if (switchVehicle) {
                    if (valid && active && vehicle.unit && newScript && !zone.triggers.empty())
                        out->vehicleChanges.push_back({scene.name, vehicle.unit, newScript, scene.delay,
                                                       std::move(zone.triggers)});
                    break;
                }
                if (wreck && valid && !active && !conditional && vehicle.unit && scene.name) {
                    vehicle.enabled = false;
                    vehicle.name = scene.name;
                    out->vehicleDestructions.push_back(std::move(vehicle));
                    break;
                }
                if (animation) {  // CActivateAnimProp::ParseLine 0x2d2118
                    if (valid && active && clipActivation.prop && !zone.triggers.empty()) {
                        clipActivation.name = scene.name;
                        clipActivation.triggers = std::move(zone.triggers);
                        out->animationActivations.push_back(std::move(clipActivation));
                    }
                    break;
                }
                if (physics) {  // CActivatePhysics::ParseLine 0x2d6a80
                    if (valid && active && activation.prop && !zone.triggers.empty()) {
                        activation.name = scene.name;
                        activation.triggers = std::move(zone.triggers);
                        out->physicsActivations.push_back(std::move(activation));
                    }
                    break;
                }
                if (flight || wreck) {
                    if (!valid || !active || (conditional && zone.triggers.empty())) break;
                    if (flight && !type.empty() && path.end) {
                        path.name = scene.name;
                        path.type = CalcStrCRC(type.c_str());
                        if (conditional) path.triggers = std::move(zone.triggers);
                        out->scriptedFlights.push_back(std::move(path));
                    } else if (wreck && conditional && vehicle.unit) {
                        vehicle.name = scene.name;
                        vehicle.triggers = std::move(zone.triggers);
                        out->vehicleDestructions.push_back(std::move(vehicle));
                    }
                    break;
                }
                if (report) {  // CActivateReport::ParseLine 0x2d6e48
                    if (valid && active && scene.name && (!conditional || !zone.triggers.empty())) {
                        radio.name = scene.name;
                        if (conditional) radio.triggers = std::move(zone.triggers);
                        out->reports.push_back(std::move(radio));
                    }
                    break;
                }
                // CActivateObjective::ParseLine 0x2d5ee8. OVR_ records
                // supply the overall GPS text, not an active marker.
                if (objective) {
                    if (active && overall) out->overallDescription = goal.description;
                    else if (valid && !overall && scene.name && goal.locator && (!conditional || !zone.triggers.empty())) {
                        goal.active = active;
                        goal.name = scene.name;
                        if (conditional) goal.triggers = std::move(zone.triggers);
                        out->objectives.push_back(std::move(goal));
                    }
                    break;
                }
                if (resume) {
                    if (active && valid && !zone.triggers.empty())
                        out->resumeCinemas.push_back({scene.name, std::move(zone.triggers)});
                    break;
                }
                // CPermanentTrigger::ParseLine 0x2d8928. Update=0 writes once.
                if (permanent) {
                    if (valid && (active || scene.name) && setter.target && (!conditional || !zone.triggers.empty())) {
                        setter.active = active;
                        setter.name = scene.name;
                        setter.delay = scene.delay;
                        if (conditional) setter.triggers = std::move(zone.triggers);
                        out->permanentTriggers.push_back(std::move(setter));
                    }
                    break;
                }
                // CEndGame::ParseLine 0x2d8300. PlayImmediately invokes OnLose
                // on the trigger edge. Passive overrides require a separate loss.
                if (loss) {
                    const auto clip = useCinematic ? zone.cinematic : CalcStrCRC("E_DefaultEndGame");
                    if (active && valid && clip && !zone.triggers.empty())
                        out->losses.push_back({clip, scene.delay, std::move(zone.triggers), immediate});
                    break;
                }
                // CWinBehavior::ParseLine 0x2d9060 always uses its trigger list.
                if (win) {
                    if (valid && active && nextLevel && !zone.triggers.empty())
                        out->wins.push_back({nextLevel, std::move(zone.triggers)});
                    break;
                }
                zone.permanent = type == "Permanent No Go";
                if (type == "Exit Cursor") zone.exitName = scene.name;
                if (!conditional) zone.triggers.clear();
                if (cinema) {
                    scene.active = active;
                    scene.cursor = cursor;
                    scene.reactivate = repeat;
                    if (scene.reactivate) scene.timedReactivate = false;
                    if (!cursor) scene.box = useActor ? actorBox : 0;
                    if (!bravo) scene.bravoCinematic = 0;
                    if (useActor) scene.root = 0;
                    const bool boxRoot = useActor && scene.box && actorBox == scene.box;
                    // OnActivate (0x2d33a8) schedules OnPlay independently of
                    // the optional pause and end notifications (ParseLine 0x2d44c8).
                    const bool direct = !cursor && (scene.root || boxRoot);
                    if (valid && (active || scene.name) && scene.cinematic && ((cursor && scene.box && (boxRoot || scene.root)) || direct) &&
                        (!conditional || !zone.triggers.empty())) {
                        scene.triggers = std::move(zone.triggers);
                        out->triggeredCinemas.push_back(std::move(scene));
                    }
                    break;
                }
                if (valid && active && zone.area && (zone.exitName || zone.permanent || type == "Temporary No Go") &&
                    (!conditional || !zone.triggers.empty()))
                    out->noGo.push_back(std::move(zone));
                break;
            }
            const bool bmp = text.starts_with("[CVehicleBMPDescriptor]");
            const bool stationary = text.starts_with("[CVehStaticDescriptor]");
            const bool patrol = text.starts_with("[CMoveAlongPathDescriptor]");
            const bool emplaced = text.starts_with("[CFixedWeaponDescriptor]");
            const bool fixedActor = emplaced || text.starts_with("[CStaticDescriptor]");
            const bool change = text.starts_with("[CChangeDescriptor]");
            const bool deactivate = text.starts_with("[CDeactivateDescriptor]");
            const bool dead = text.starts_with("[CDeadBehaviorDescriptor]");
            // CMoveToPoint::ParseLine 0x2dada8. The level exporter uses a lower-case t.
            const bool point = text.starts_with("[CMovetoPointDescriptor]") || text.starts_with("[CMoveToPointDescriptor]");
            const bool moveAndFire = text.starts_with("[CMoveAndFireDescriptor]");
            const bool technical = text.starts_with("[CTechnicalVehicleDescriptor]");
            const bool teleport = text.starts_with("[CTeleportDescriptor]");
            const bool actor = technical || teleport || patrol || point || dead || fixedActor || change ||
                               deactivate || moveAndFire;
            const bool hasDifficulty = technical || patrol || emplaced || moveAndFire;
            if (!actor && !bmp && !stationary && !text.starts_with("[CVehPlaybackStreamDescriptor]")) break;
            // COpforBehavior::ParseLine 0x2dbe50: the group targets and their masks, read before the quotes go
            int threatMask = -1;
            if (patrol || moveAndFire || fixedActor) {
                static constexpr std::pair<const char*, int> kGroups[] = {
                    {"Target = \"TF_SOLDIERS\"", 1}, {"Target = \"TF_OPFORS\"", 2}, {"Target = \"TF_CIVILIANS\"", 4},
                    {"Target = \"TF_SOLDIERS & TF_CIVILIANS\"", 5}};
                for (const auto& [line, mask] : kGroups)
                    if (text.find(line) != std::string::npos) threatMask = mask;
            }
            for (auto& c : text)
                if (c == 0 || c == '=' || (!stationary && c == '"')) c = ' ';
            std::istringstream input(text);
            std::string key, value;
            // Training starts named, inactive behaviours from ActivateOF.
            if (actor) {
                game::LevelActorMove motion;
                motion.threatMask = threatMask;
                // (CFixedWeapon is a CFireAndRetreat: its Setup 0x2ca858 runs COpforBehavior::Setup too)
                motion.opforBehavior = patrol || moveAndFire || fixedActor;
                bool hasPosture = false, active = false, animated = false;
                uint32_t trigger = 0;
                int count = 0, condition = -1;
                float delay = -1, number = 0;
                // the exporter writes unset names as "<None>" or "none"
                const auto named = [](const std::string& v) {
                    return v == "<None>" || v == "none" || v == "NONE" || v.empty() ? 0u : CalcStrCRC(v.c_str());
                };
                bool react = false, conditional = false;
                motion.deactivate = deactivate;
                motion.scriptedDown = dead;
                motion.moveToPoint = point;
                motion.teleport = teleport;
                motion.technicalCrew = technical;
                while (input >> key) {
                    if (key == "name" && input >> value) motion.name = CalcStrCRC(value.c_str());
                    else if (key == "Unit" && input >> value) motion.unit = CalcStrCRC(value.c_str());
                    else if (patrol && key == "Path" && input >> value) motion.patrolPath = CalcStrCRC(value.c_str());
                    else if (patrol && key == "TimeDelay") input >> motion.waypointDelay;
                    else if (patrol && key == "IsAnimated" && input >> value) motion.animatedStop = value == "1";
                    else if (patrol && key == "Loop" && input >> value) motion.loop = value == "1";
                    else if (patrol && key == "WaitAndSee" && input >> value) motion.waitAndSee = value == "1";
                    else if (key == "Easy" && input >> value) (hasDifficulty ? motion.easy : motion.behaviorEasy) = value == "1";
                    else if (key == "Hard" && input >> value) (hasDifficulty ? motion.hard : motion.behaviorHard) = value == "1";
                    else if (emplaced && key == "Suppress" && input >> value)
                        motion.fireMode = CalcStrCRC(value == "1" ? "Suppress" : "PointFire");
                    else if (point && key == "StayActiveOnDestination" && input >> value) motion.stayActive = value == "1";
                    else if (point && (key == "PrefixAnimation" || key == "Animation") && input >> value)
                        animated |= value != "none" && value != "NONE";
                    else if (key == (point || teleport ? "PointName" : "Locator") && input >> value) motion.locator = CalcStrCRC(value.c_str());
                    else if (key == (point || teleport ? "Script" : "FinishedScript") && input >> value &&
                             value != "<None>" && value != "NONE" && value != "none")
                        motion.finishedScript = CalcStrCRC(value.c_str());
                    else if (key == "Invincible" && input >> value) motion.invincible = value == "1";
                    else if (key == "Reactivation" && input >> value) motion.reactivation = value == "1";
                    else if (key == "ReactTrigger" && input >> std::quoted(value) && value != "NONE" &&
                             value != "<None>" && value != "none")
                        motion.reactTrigger = CalcStrCRC(value.c_str());
                    else if (key == "Target" && input >> value) motion.target = CalcStrCRC(value.c_str());
                    else if (key == "TargetLock" && input >> value) motion.targetLock = value == "1";
                    else if (key == "FireMode" && input >> value) motion.fireMode = CalcStrCRC(value.c_str());
                    else if (emplaced && key == "EmplacedWeapon" && input >> value)
                        motion.emplacedWeapon = CalcStrCRC(value.c_str());
                    else if (emplaced && key == "FirePoint" && input >> value) motion.firePoint = CalcStrCRC(value.c_str());
                    else if (fixedActor && key == "HoldFire" && input >> value) motion.holdFire = value == "1";
                    else if (fixedActor && key == "Delay") input >> motion.staticDelay;
                    // CStatic::ParseLine 0x2cf648 (GetInt: the exporter writes the counts as floats)
                    else if (!emplaced && fixedActor && key == "UseRPG" && input >> number) motion.useRPG = int(number) == 1;
                    else if (!emplaced && fixedActor && key == "RPGAmmo" && input >> number) motion.rpgAmmo = int(number);
                    else if (!emplaced && fixedActor && key == "RPGLoaded" && input >> number)
                        motion.rpgLoaded = int(number) == 1;
                    else if (!emplaced && fixedActor && key == "ThrowGrenades" && input >> number)
                        motion.throwGrenades = int(number) == 1;
                    else if (!emplaced && fixedActor && key == "ThrowImmediately" && input >> number)
                        motion.throwImmediately = int(number) == 1;
                    else if (!emplaced && fixedActor && key == "GrenadeTimer") input >> motion.grenadeTimer;
                    else if (!emplaced && fixedActor && key == "GrenadeAmmo" && input >> number)
                        motion.grenadeAmmo = int(number);
                    else if (!emplaced && fixedActor && key == "GrenadePath" && input >> value)
                        motion.grenadePath = named(value);
                    else if (!emplaced && fixedActor && key == "OutOfAmmo" && input >> value)
                        motion.outOfAmmo = named(value);
                    // CBehavior::ParseLine 0x2dd890
                    else if (key == "GrenadeRange") input >> motion.grenadeRange;
                    else if (key == "GrenadeDelay") input >> motion.grenadeDelay;
                    else if (key == "GrenadeRunaway" && input >> value)
                        motion.grenadeRunaway = named(value);
                    else if (key == "BulletProof" && input >> number) motion.bulletProof = int(number) != 0;
                    // COpforBehavior::ParseLine 0x2dbe50
                    else if (key == "SwapWeapon" && input >> number) motion.swapWeapon = int(number) == 1;
                    else if (key == "WeaponType" && input >> value) motion.weaponType = named(value);
                    else if (key == "WeaponAmmo" && input >> number) motion.weaponAmmo = int(number);
                    // CDeadBehavior::ParseLine 0x2da678
                    else if (dead && key == "ThrowDude" && input >> number) motion.throwDude = int(number) == 1;
                    else if (dead && key == "TargetPoint" && input >> value) motion.targetPoint = named(value);
                    else if (dead && key == "Force") input >> motion.force;
                    else if (key == "Reaction" && input >> value) react = value == "1";
                    else if (key == (patrol ? "NewScript" : "RScript") && input >> value && value != "<None>" && value != "NONE")
                        motion.reactionScript = CalcStrCRC(value.c_str());
                    else if (key == "RunType" && input >> value) {
                        // EnumRunType (0x2cc1f8, 0x2cdcb8). The exported
                        // rush names denote postures 12 and 13 respectively.
                        hasPosture = true;
                        if (value == "MOVE_RUN") motion.posture = game::MOVE_RUN;
                        else if (value == "MOVE_WLK") motion.posture = game::MOVE_WLK;
                        else if (value == "MOVE_WLK_TAGGED") motion.posture = game::MOVE_WLK_TAGGED;
                        else if ((patrol || moveAndFire) && value == "MOVE_RSH_SIGHT") motion.posture = game::MOVE_RSH;
                        else if ((patrol || moveAndFire) && value == "MOVE_RSH") motion.posture = game::MOVE_RSH_LOW;
                        else if (moveAndFire) {
                            // EnumRunType 0x2cc1f8 stores the distance per clip, not a velocity.
                            static constexpr struct { const char* type; const char* clip; uint32_t stride; } runs[] = {
                                {"FAST_N-GAGE_LEFT", "sld_runCoverFire_fast_W", 0x404824dd},
                                {"FAST_N-GAGE_RIGHT", "sld_runCoverFire_fast_E", 0x404824dd},
                                {"SLOW_N-GAGE_LEFT", "sld_runCoverFire_slow_W", 0x3fc6e7d5},
                                {"SLOW_N-GAGE_RIGHT", "sld_runCoverFire_slow_E", 0x3fc146b2},
                            };
                            hasPosture = false;
                            for (const auto& run : runs) {
                                if (value != run.type) continue;
                                motion.coverFireClip = run.clip;
                                motion.coverFireStride = std::bit_cast<float>(run.stride);
                                hasPosture = true;
                                break;
                            }
                        } else hasPosture = false;
                    } else if (key == "active" && input >> value) active = value == "1";
                    else if (!change && key == "UseTrigger" && input >> value) conditional = value == "1";
                    else if (change && (key == "NewScript" || key == "Behavior") && input >> value) {
                        // 0x2d9368. The exporter repeats NewScript in Behavior.
                        auto& targets = motion.changeTargets;
                        const auto target = CalcStrCRC(value.c_str());
                        if (target && value != "<None>" && std::find(targets.begin(), targets.end(), target) == targets.end())
                            targets.push_back(target);
                    }
                    else if (change && key == "ChangeDelay") input >> delay;
                    else if (key == "trigger" && input >> value >> condition) {
                        trigger = CalcStrCRC(value.c_str());
                        // CInactiveBehavior::Setup (0x2da790) uses the same
                        // expression as other behaviors, including down targets.
                        motion.triggers.push_back(termFor(trigger, condition));
                        ++count;
                    }
                }
                if (change) {
                    if (!active || !motion.name || motion.changeTargets.empty() || !(delay >= 0) ||
                        !std::isfinite(delay) || count == 0 || !input.eof()) break;
                    motion.changeDelay = delay;
                    motion.finishedScript = motion.changeTargets.front();
                    if (count == 1 && !condition) {
                        motion.activationTrigger = trigger;
                        // Training binds the same-unit down event when the
                        // opponent spawns, in LessonBase::ActivateOF.
                        if (motion.unit && motion.triggers.front().downTarget == motion.unit)
                            motion.downDelay = delay;
                    }
                    out->actorMoves.push_back(std::move(motion));
                    break;
                }
                motion.startStatic = fixedActor && active && !conditional;
                if (motion.reactivation && motion.reactTrigger && !active && conditional)
                    motion.preActivate = motion.triggers;
                else motion.reactivation = false;
                if (!active || !conditional) motion.triggers.clear();
                if (!react || fixedActor) motion.reactionScript = 0;
                if (fixedActor) motion.locator = 0;
                const bool destination = patrol ? motion.patrolPath && hasPosture :
                                                  motion.locator && (hasPosture || teleport || (point && !animated));
                if (motion.name && motion.unit && (destination || fixedActor || deactivate || dead || (technical && active) ||
                                                   motion.activationTrigger))
                    out->actorMoves.push_back(motion);
                break;
            }
            bool active = false;
            game::LevelVehicleMove move;
            game::LevelVehicleEffect effect;
            game::LevelVehicleBMP behavior;
            int useTrigger = stationary ? 0 : 1, cease = 0;
            bool valid = true, changeAtEnd = false;
            while (input >> key) {
                if (key == "active" && input >> std::quoted(value)) active = value == "1";
                else if (key == "Unit" && input >> std::quoted(value)) move.unit = CalcStrCRC(value.c_str());
                else if (key == "name" && input >> std::quoted(value)) move.name = CalcStrCRC(value.c_str());
                else if (key == "ChangeAtEnd" && input >> std::quoted(value)) changeAtEnd = value == "1";
                else if (key == "NewScript" && input >> std::quoted(value) && value != "<None>") move.next = CalcStrCRC(value.c_str());
                else if (key == "Manual" && input >> std::quoted(value) && value != "<None>") move.manual = CalcStrCRC(value.c_str());
                else if (key == "PlaybackStream") input >> std::quoted(move.stream);
                else if (key == "trigger" && input >> std::quoted(value)) {
                    const uint32_t name = CalcStrCRC(value.c_str());
                    int flags;
                    if (!name || !(input >> flags) || flags < 0 || flags > 7 ||
                        (!move.triggers.empty() && !(flags & 6))) {
                        valid = false;
                        break;
                    }
                    move.triggers.push_back(termFor(name, flags));
                } else if (key == "UseTrigger") input >> useTrigger;
                else if (bmp && key == "Target" && input >> std::quoted(value)) behavior.target = CalcStrCRC(value.c_str());
                // CVehBMP::ParseLine 0x2d0750
                else if (bmp && CalcStrCRC(key.c_str()) == CalcStrCRC("DownTime")) {
                    if (!(input >> behavior.downTime)) valid = false;
                } else if (bmp && CalcStrCRC(key.c_str()) == CalcStrCRC("FOVDot")) {
                    if (!(input >> behavior.fovDot)) valid = false;
                } else if (key == "TargetPrimary" && input >> std::quoted(value)) {
                    // CVehStatic::ParseTarget 0x2d1ac0 stores a mask or a name in the same field.
                    const auto id = CalcStrCRC(value.c_str());
                    effect.group = true;
                    if (id == CalcStrCRC("TF_SOLDIERS")) effect.path = 1;
                    else if (id == CalcStrCRC("TF_OPFORS")) effect.path = 2;
                    else if (id == CalcStrCRC("TF_CIVILIANS")) effect.path = 4;
                    else if (id == CalcStrCRC("TF_SOLDIERS & TF_CIVILIANS")) effect.path = 5;
                    else {
                        effect.group = false;
                        effect.path = id;
                    }
                }
                else if (key == "MinBurstWait") input >> effect.minWait;
                else if (key == "MaxBurstWait") input >> effect.maxWait;
                else if (key == "MinBurstLength") input >> effect.minLength;
                else if (key == "MaxBurstLength") input >> effect.maxLength;
                else if (key == "CeaseFire") input >> cease;
            }
            if (!valid || (!active && !move.name) || !move.unit) break;
            if (bmp) {
                // OnActivate 0x2cfdb8 creates each trigger when the script starts.
                // Even inactive scripts need the complete ordered list.
                behavior.name = move.name;
                behavior.unit = move.unit;
                behavior.enabled = active;
                behavior.triggers = std::move(move.triggers);
                out->vehicleBMPs.push_back(std::move(behavior));
                break;
            }
            move.enabled = active;
            if (!changeAtEnd) move.next = 0;
            if (!active || !useTrigger) move.triggers.clear();
            else if (move.triggers.empty()) break;
            if (stationary && (cease || (effect.path && effect.maxLength > 0))) {
                effect.cease = cease != 0;
                effect.unit = move.unit;
                effect.enabled = active;
                effect.name = move.name;
                effect.triggers = std::move(move.triggers);
                out->vehicleEffects.push_back(effect);
            }
            if (!stationary && !move.stream.empty()) {
                // CVehPlaybackStream::ParseLine 0x2d1268
                if (move.stream.find(".stream") == std::string::npos) move.stream += ".stream";
                out->vehicleMoves.push_back(std::move(move));
            }
            break;
        }
        case FourCC("APRP"):
            // CAnimProp::CreateAnimProp 0x132468 dispatches on the class,
            // then InitInstance 0x131e40 copies the root transform.
            if (r.size < 0x60) break;
            if (r.U32(0x40) == CalcStrCRC("animprop") || r.U32(0x40) == CalcStrCRC("helicopter") ||
                r.U32(0x40) == CalcStrCRC("planecrash")) {
                e.kind = LevelEntry::AnimatedProp;
                e.index = int(out->animatedProps.size());
                out->animatedProps.push_back({r.Matrix(0), r.U32(0x44), r.U32(0x48)});
                out->animatedProps.back().helicopter = r.U32(0x40) == CalcStrCRC("helicopter");
                out->animatedProps.back().planeCrash = r.U32(0x40) == CalcStrCRC("planecrash");
                out->animatedProps.back().hasActor = r.U8(0x54) != 0;
            } else if (r.U32(0x40) == CalcStrCRC("reconchopper")) {
                game::LevelProp p;
                p.matrix = r.Matrix(0), p.nameCrc = r.U32(0x44), p.meshCrc = r.U32(0x48);
                p.cellPrototype = -1;
                e.index = int(out->recon.size());
                out->recon.push_back(p);
            }
            break;
        case FourCC("VHCL"): {
            // CVehicle::InitInstance 0x124e68 passes the first 0x5c bytes to CProp and +0x64 to the physics factory.
            e.index = int(out->vehicles.size());
            game::LevelProp p;
            p.matrix = r.Matrix(0), p.nameCrc = r.U32(0x40), p.meshCrc = r.U32(0x44), p.value = r.F32(0x54);
            p.cellPrototype = r.S32(0x48);
            p.healthPercent = r.F32(0x4c);
            p.degradable = r.U8(0x58) != 0;
            p.ownGroup = r.U8(0x59) != 0;
            p.pinned = r.U8(0x5a) != 0;
            p.removeCellOnBreak = (r.U8(0x5c) & 1) != 0;
            p.hasActor = r.U8(0x5b) != 0;
            // CVehicle::InitInstance passes the side to CAIVehicle::Setup (0x253bf0).
            out->vehicles.push_back({p, r.U32(0x64), r.U16(0x68), r.F32(0x70), r.U32(0x6c)});
            break;
        }
        default: break;
        }
        out->entries.push_back(e);
    }
}

}  // namespace fsw
