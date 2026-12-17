#include "main/content.h"
#include "game/cinematic.h"
#include "import/pc/files.h"

#include <algorithm>
#include <cfloat>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "bolt/mmifile.h"
#include "game/ai.h"
#include "game/ai_actions.h"
#include "game/ai_voice.h"
#include "game/camera.h"
#include "game/hud_cmd.h"
#include "game/objects.h"
#include "game/weapon.h"
#include "game/hud_widgets.h"
#include "game/orator.h"
#include "game/physics.h"
#include "interface/crc.h"
#include "mmi/controller.h"
#include "managers/random_manager.h"
#include "mmi/system.h"
#include "script/script.h"
#include "script/script_manager.h"
#include "script/triggers.h"
#include "sound/sound_engine.h"

namespace fsw::game {

namespace {
constexpr float kRestoreCameraValue = -2e6f;

uint32_t Rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// CSceneManager::FindRootByNameStrStr: a root object whose name holds `name` (lower case). The port looks through the
// soldiers' names (the actors the lesson lines name).
CAISoldier* FindActor(const std::string& lowerName) {
    for (CAISoldier* s : CAIManager::Get()->AllSoldiers()) {
        const char* n = InvertCRC(s->name);
        if (n && Lower(n).find(lowerName) != std::string::npos) return s;
    }
    return nullptr;
}

// CCinematic::FindActorFromString 0x17a4e8 without a wildcard: CSceneManager::FindByNameStrStr (the first scene object
// whose name holds the text before "->", lower case), then the named child after "->". -1 when none.
int FindSceneObject(ZeroWorld& world, const std::string& selector) {
    const size_t child = selector.find("->");
    const std::string name = Lower(selector.substr(0, std::min(child, size_t(0x7f))));
    if (name.empty()) return -1;
    for (const auto& object : CSceneManager::Get()->Objects()) {
        const char* nodeName = InvertCRC(world.NodeAt(object.node).nameCrc);
        if (nodeName && Lower(nodeName).find(name) != std::string::npos) {
            if (child != std::string::npos) return world.Find(object.node, CalcStrCRC(selector.c_str() + child + 2));
            const auto* prop = CPropManager::Get()->FindAnimationInstance(world.NodeAt(object.node).nameCrc);
            return prop && prop->world == &world && prop->node == object.node ? prop->MotionNode() : object.node;
        }
    }
    return -1;
}

// CMissionScript::OnEnterExitHumvee 0x2e58f8: the soldier seats and their clips (the exits are placed at the seat).
struct Seat {
    uint32_t crc;
    const char* clip;
    bool exit;
};
constexpr Seat kSeats[] = {
    {0x88b9200bu, "sld1_exit_soldier_RF", true},     // RF_EXIT
    {0xe41915ebu, "sld1_exit_soldier_RB", true},     // RB_EXIT
    {0xd660f410u, "sld1_exit_soldier_LB", true},     // LB_EXIT
    {0xd3f50c7fu, "sld1_exit_soldier_LB2", true},    // LB2_EXIT
    {0x4ea3c1f7u, "sld1_enter_soldier_RF", false},   // RF_ENTER
    {0x773f7c04u, "sld1_enter_soldier_RB", false},   // RB_ENTER
    {0xd36ed1fau, "sld1_enter_soldier_LB", false},   // LB_ENTER
    {0x5153d591u, "sld1_enter_soldier_LB2", false},  // LB2_ENTER
};

// OnEnterExitHumvee for a seat row once its trigger fires: the script on, an exit hidden (its clip's exit event
// shows it and hides the dummy) and put at the seat locator, an enter shown where its path ended; then the clip.
void OnEnterExitHumvee(uint32_t name, uint32_t vehicle, uint32_t seatCrc) {
    const Seat* seat = nullptr;
    for (const Seat& k : kSeats)
        if (k.crc == seatCrc) seat = &k;
    auto* prop = CPropManager::Get()->FindGenericProp(vehicle);
    if (!seat || !prop || !prop->world || prop->node < 0) return;
    CAISoldier* actor = nullptr;
    for (auto* s : CAIManager::Get()->AllSoldiers())
        if (s->name == name) actor = s;
    if (!actor || !actor->human) return;
    auto* human = actor->human;
    script::SetHumanActive(actor, true);
    if (human->world && human->node >= 0) {
        auto& flags = human->world->NodeAt(human->node).flags;
        flags = seat->exit ? flags | 2u : flags & ~2u;
    }
    if (seat->exit) {
        const int node = prop->world->Find(prop->node, seatCrc);
        if (node < 0) return;
        const auto matrix = prop->world->World(node);
        const auto dir = matrix.Row(2);
        script::HumanKillAIActions(actor);
        // 0x2e5dd0..0x2e5df0: the soldier's SetInitialPosition (vtable 0x114: the ground ray, and the head cache
        // +0x454 invalidated, so the eye follows the soldier out of the humvee) and SetInitialOrientation (0x11c)
        // with the seat locator's translation and row 2
        human->SetInitialPosition(*prop->world, matrix.Translation());
        script::SetInitialOrientation(actor, dir);
    }
    if (!human->set || !human->tables) return;
    // CSoldier::QueueCinAnimation 0x119010 (vtable 0x184): the soldier's own set first, then s_CustomAnims (the
    // playing cinematic's clips); no clip, nothing queued.
    const auto clip = CalcStrCRC(seat->clip);
    const scene::Animation* found = nullptr;
    for (const auto& a : human->set->anims)
        if (!found && a.nameCrc == clip) found = &a;
    if (const auto* custom = CCinematicManager::Get()->CustomAnims())
        for (const auto& a : *custom)
            if (!found && a.nameCrc == clip) found = &a;
    if (!found) {
        MMI::BootLog("cinematic: %s has no clip %s (s_CustomAnims %s)", InvertCRC(name) ? InvertCRC(name) : "?",
                     seat->clip, CCinematicManager::Get()->CustomAnims() ? "set" : "null");
        return;
    }
    human->QueueAnim(HumanAnim::CUSTOM, IDLE_NONE, 1, 0, {found, 0}, {}, 0, 1, 1);
    human->CreateTransition(IDLE_STD, IDLE_STD, 0, 0, 0, 0);
}

// CMissionScript::OnEnterExitHumvee 0x2e58f8, civilian M923 exit.
constexpr uint32_t kPassengerExit = 0x1f708921;  // med_passenger_getout_locator
void PassengerExit(const CinEntry& entry, uint32_t name, uint32_t vehicle) {
    auto* prop = CPropManager::Get()->FindGenericProp(vehicle);
    if (!prop || !prop->world || prop->node < 0) return;
    const int seat = prop->world->Find(prop->node, kPassengerExit);
    if (seat < 0) return;
    const auto matrix = prop->world->World(seat);
    const auto dir = matrix.Row(2);
    for (auto* actor : CAIManager::Get()->AllSoldiers()) {
        if (actor->name != name) continue;
        auto* civ = dynamic_cast<CCivilian*>(actor->body);
        if (!civ) break;
        script::HumanKillAIActions(actor);
        script::SetHumanActive(actor, true);
        civ->curAngle = Zero_atan2(dir.x, dir.z);
        civ->SetCurrPosition(matrix.Translation());
        for (const auto& a : entry.civilianAnimations) {
            if (a.nameCrc != CalcLowerCRC("sld1_m923_Passenger_GetOut")) continue;
            civ->ClearQueue();
            civ->QueueAnim(HumanAnim::CUSTOM, IDLE_NONE, 1, 0, {&a, 0}, {}, 0, 1, 1);
            break;
        }
        break;
    }
}

std::optional<float> CameraValue(const std::string& text) {
    if (text.empty()) return {};
    if (Lower(text) == "restore") return kRestoreCameraValue;
    return std::strtof(text.c_str(), nullptr);
}
}  // namespace

// CIN animation chunks have their own relocation base per DATA record. Track keys
// use the same packing as the animation sets in the level, all in the main block.
static bool ReadCinAnimation(const uint8_t* p, size_t size, size_t offset, size_t stride, scene::Animation& a) {
    if (offset > size || size - offset < stride) return false;
    auto fits = [size](uint32_t start, uint32_t count, size_t stride) {
        return start <= size && count <= (size - start) / stride;
    };
    auto real = [](const uint8_t* src) {
        float value;
        std::memcpy(&value, src, sizeof value);
        return value;
    };
    const auto* header = p + offset;
    a.nameCrc = Rd32(header);
    a.duration = real(header + 16);
    const uint32_t tracks = Rd32(header + 4), count = Rd32(header + 8);
    const uint32_t events = Rd32(header + stride - 8), ne = Rd32(header + stride - 4);
    if (count < 2 || count > 1024 || !std::isfinite(a.duration) || !fits(tracks, count, 20) || !fits(events, ne, 12) || !(a.duration > 0)) return false;
    for (size_t i = 0; i < count; ++i) {
        const uint8_t* t = p + tracks + i * 20;
        const uint32_t r = Rd32(t), nr = Rd32(t + 4), x = Rd32(t + 8), nx = Rd32(t + 12);
        if (!fits(r, nr, 8) || !fits(x, nx, 6)) return false;
        auto& track = a.tracks.emplace_back();
        track.scale = real(t + 16);
        track.rot.resize(size_t(nr) * 4);
        track.pos.resize(size_t(nx) * 3);
        if (nr) std::memcpy(track.rot.data(), p + r, size_t(nr) * 8);
        if (nx) std::memcpy(track.pos.data(), p + x, size_t(nx) * 6);
    }
    for (size_t i = 0; i < ne; ++i) {
        const uint8_t* e = p + events + i * 12;
        a.events.push_back({real(e), Rd32(e + 4), Rd32(e + 8)});
    }
    return true;
}

// CSoldier::QueueCinAnimation 0x119010 and CCivilian::QueueCinAnimation 0x103f68.
// The two routines use separate banks and transition tables but the same rule format.
bool CinEntry::QueueAnimation(CHuman& body, const char* name) const {
    if (body.IsMoving() || body.queue.empty()) return false;
    auto* civ = dynamic_cast<CCivilian*>(&body);
    auto* soldier = dynamic_cast<CSoldier*>(&body);
    if (civ ? body.bodyState >= 4 : !soldier || soldier->carried || !soldier->tables) return false;
    const auto& clips = civ ? civilianAnimations : animations;
    const auto& idles = civ ? civilianIdles : soldierIdles;
    const auto& triggers = civ ? civilianTriggers : soldierTriggers;
    auto transition = [&](int from, int to, float blend) {
        // A cinematic idle can have no standard base. Never index the table with IDLE_NONE.
        if (from == IDLE_NONE) from = to;
        if (civ) civ->QueuePosture(from, to, blend);
        else soldier->CreateTransition(from, to, 0, 0, 0, blend);
    };
    const auto standard = [&](uint32_t key) -> int {
        if (!key) return IDLE_NONE;
        if (soldier) {
            // GetStdIdle 0x118b90
            for (int i = 0; i < IDLE_COUNT; ++i)
                if (soldier->tables->stdIdles[i] == key) return i;
            return IDLE_NONE;
        }
        // s_StdIdles 0x4f4b98
        if (key == CalcLowerCRC("IDLE_STD")) return CCivilian::Stand;
        if (key == CalcLowerCRC("CIV_IDLE_CWR")) return CCivilian::Cower;
        if (key == CalcLowerCRC("CIV_IDLE_KNL")) return CCivilian::Kneel;
        return -1;
    };
    const auto find = [&](uint32_t key) -> const scene::Animation* {
        const int i = body.set ? body.set->Find(key) : -1;
        if (i >= 0) return &body.set->anims[size_t(i)];
        for (const auto& a : clips)
            if (a.nameCrc == key) return &a;
        return nullptr;
    };
    auto append = [&](int mode, int idle, const scene::Animation* clip) {
        if (clip) body.QueueAnim(mode, idle, 0, 0, {clip, 0}, {}, 0, 1, 1);
    };
    // QueueStdIdle 0x118bd0 / 0x103b28 uses the tail, including the exit of a cinematic idle.
    auto posture = [&](int to) {
        const auto& tail = body.queue.back();
        const bool idle = tail.mode == HumanAnim::IDLE;
        int from = idle ? tail.idle : to;
        if (tail.mode == HumanAnim::CUSTOM_IDLE && tail.anim.anim) {
            for (const auto& rule : idles) {
                if (rule.key != tail.anim.anim->nameCrc) continue;
                from = standard(rule.base);
                append(HumanAnim::CUSTOM, from, find(rule.exit));
                break;
            }
        }
        transition(from, to, idle ? 1 : 0);
        body.SetIdlePosture(to);
    };
    const uint32_t key = CalcLowerCRC(name);
    if (const int idle = standard(key); idle >= 0) {
        posture(idle);
        return true;
    }
    const auto* clip = find(key);
    if (!clip) return false;
    // QueueCinIdle 0x118e08 / 0x103d60 only plays the entrance from a standard idle.
    for (const auto& rule : idles) {
        if (rule.key != key) continue;
        const int base = standard(rule.base);
        if (body.queue.back().mode == HumanAnim::IDLE && base >= 0) {
            transition(body.queue.back().idle, base, 1);
            append(HumanAnim::CUSTOM, base, find(rule.enter));
        }
        append(HumanAnim::CUSTOM_IDLE, IDLE_NONE, clip);
        return true;
    }
    for (const auto& rule : triggers) {
        if (rule.key != key) continue;
        // PAL retries QueueCinIdle with the trigger itself for a nonstandard
        // source. It already missed above, so no source idle is appended.
        if (const int from = standard(rule.from); from >= 0) posture(from);
        append(HumanAnim::CUSTOM, IDLE_NONE, clip);
        if (const int to = standard(rule.to); to >= 0) {
            transition(to, to, 0);
            body.SetIdlePosture(to);
        } else if (rule.to) {
            append(HumanAnim::CUSTOM_IDLE, IDLE_NONE, find(rule.to));
        }
        return true;
    }
    return false;
}

bool ParseCin(const uint8_t* data, size_t size, CinFile* out, std::string* error, bool pc) {
    auto fail = [&](const char* what) {
        if (error) *error = what;
        return false;
    };
    *out = CinFile{};
    if (size < 12) return fail("too short");
    out->version = Rd32(data);
    if (out->version != 1) return fail("not a version 1 CIN");
    // the name list
    size_t o = Rd32(data + 4);
    while (o + 4 <= size) {
        const uint32_t n = Rd32(data + o);
        o += 4;
        if (n == 0) break;
        if (o + n > size) return fail("name list runs past the end");
        std::string s(reinterpret_cast<const char*>(data + o), n);
        if (!s.empty() && s.back() == '\0') s.pop_back();
        out->names.push_back(s);
        o += n;
    }
    const uint32_t count = Rd32(data + 8);
    if (12 + size_t(count) * 32 > size) return fail("entry table runs past the end");
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t* e = data + 12 + size_t(i) * 32;
        CinEntry c;
        c.crc = Rd32(e), c.offset = Rd32(e + 4), c.size = Rd32(e + 8), c.animSize = Rd32(e + 12);
        if (size_t(c.offset) + c.size > size) return fail("entry runs past the end");
        c.csv.assign(reinterpret_cast<const char*>(data + c.offset), c.size);
        while (!c.csv.empty() && c.csv.back() == '\0') c.csv.pop_back();
        const size_t start = size_t(c.offset) + c.size;
        if (c.animSize > size - start) return fail("animation block runs past the end");
        const uint8_t* block = data + start;
        // Both formats store a second ANIM for civilians after the soldier DATA
        // and its two lookup tables (20 and 12 bytes per entry).
        size_t remaining = c.animSize;
        for (int bank = 0; bank < 2; ++bank) {
            if (remaining < 24 || Rd32(block) != 0x414e494d || Rd32(block + 16) != 0) break;
            // Same outer CIN v1 format, different CAnimation records.
            // Offsets are relative to DATA even in the PC release.
            const size_t stride = pc ? 48 : 28;
            if (remaining < 32 || Rd32(block + 24) != 0x44415441) return fail("missing animation data");
            const uint32_t bytes = Rd32(block + 28), num = Rd32(block + 4);
            // ANIM +8 locates the first record inside DATA. A preceding
            // odd halfword count can leave two bytes before record zero.
            const size_t first = pc ? Rd32(block + 8) : 0;
            if (bytes > remaining - 32 || first > bytes || num > (bytes - first) / stride)
                return fail("truncated cinematic animation");
            auto& animations = bank ? c.civilianAnimations : c.animations;
            for (size_t j = 0; j < num; ++j) {
                scene::Animation a;
                if (ReadCinAnimation(block + 32, bytes, first + j * stride, stride, a)) animations.push_back(std::move(a));
            }
            auto& idles = bank ? c.civilianIdles : c.soldierIdles;
            auto& triggers = bank ? c.civilianTriggers : c.soldierTriggers;
            const auto* rule = block + 32 + bytes;
            remaining -= 32 + size_t(bytes);
            const auto ni = Rd32(e + 16 + bank * 8), nt = Rd32(e + 20 + bank * 8);
            if (ni > remaining / 20) return fail("truncated cinematic idle rules");
            for (uint32_t j = 0; j < ni; ++j, rule += 20)
                idles.push_back({Rd32(rule), Rd32(rule + 4), Rd32(rule + 8), Rd32(rule + 12), Rd32(rule + 16)});
            remaining -= size_t(ni) * 20;
            if (nt > remaining / 12) return fail("truncated cinematic trigger rules");
            for (uint32_t j = 0; j < nt; ++j, rule += 12)
                triggers.push_back({Rd32(rule), Rd32(rule + 4), Rd32(rule + 8)});
            remaining -= size_t(nt) * 12;
            block = rule;
        }
        out->entries.push_back(std::move(c));
    }
    return true;
}

std::vector<std::vector<std::string>> ParseCsv(const std::string& text) {
    std::vector<std::vector<std::string>> rows;
    size_t i = 0;
    while (i < text.size()) {
        size_t e = text.find('\n', i);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(i, e - i);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> cols;
        if (!line.empty()) {
            size_t c = 0;
            while (true) {
                const size_t k = line.find(',', c);
                cols.push_back(line.substr(c, k == std::string::npos ? std::string::npos : k - c));
                if (k == std::string::npos) break;
                c = k + 1;
            }
        }
        rows.push_back(std::move(cols));
        i = e + 1;
    }
    return rows;
}

std::string SpeechCueName(const std::string& actor, const std::string& sound) {
    return "Speech::" + Lower("VO_" + actor + "_" + sound);
}

// ---- CCinematicManager

CCinematicManager* CCinematicManager::Get() {
    static CCinematicManager m;
    return &m;
}

// 0x17d9f8 (the constructor; the tables stay cached across missions only when the files are cached again)
void CCinematicManager::Reset() {
    m_resetCamera = m_hasCamera = false;
    ResetCamera(false);
    invincibleCast = false;  // (the constructor's +0x68)
    m_namedCast.clear();     // (the constructor's empty +0x24 list)
    m_actor = nullptr;
    SetCineractiveMode(false);
    script::CScript::SetBorders(false, false);
    done = true;
    killOnStart = false;
    current = 0;
    useCommon = true;
    lastCue.clear();
    lastLength = 0;
    m_entry = nullptr;
    m_blockActors.clear();
    m_arrivals.clear();
    m_namedCast.clear();
    m_cast.clear();
    m_aid.clear();
    m_elements.clear();
    m_paused = m_resume = m_killRequested = false;
    m_next = 0;
    m_timeLeft = 0;
    m_block = 0;
    m_subTime = 0;
    m_skipToEnd = m_subWaiting = false;
    m_ctrl.reset();
    m_actor = nullptr;
    m_otherActor = nullptr;
    m_blockSpeakers.clear();
    m_queue.clear();
}

bool CCinematicManager::Setup() {
    current = 0;
    useCommon = true;
    return true;
}

bool CCinematicManager::CacheCinData(bool common, const uint8_t* data, size_t size, bool pc) {
    CinFile& t = common ? m_common : m_level;
    std::string err;
    if (!ParseCin(data, size, &t, &err, pc)) {
        t = CinFile{};
        return false;
    }
    return true;
}

std::vector<scene::Animation*> CCinematicManager::SoldierClips() {
    std::vector<scene::Animation*> clips;
    for (auto* file : {&m_common, &m_level})
        for (auto& entry : file->entries)
            for (auto& clip : entry.animations) clips.push_back(&clip);
    return clips;
}

bool CCinematicManager::CacheCinFiles(bool common, const char* level) {
    std::string path = "Cinemati\\common.CIN";
    if (!common) {
        const std::string l = level ? level : "";
        std::string name = l;
        if (l.find("training") != std::string::npos) name = "train" + l.substr(std::min<size_t>(8, l.size()));
        if (l.find("Chapter") != std::string::npos) name = "chap" + l.substr(std::min<size_t>(7, l.size()));
        if (l.find("Epilogue") != std::string::npos) name = "DL" + l.substr(std::min<size_t>(8, l.size()));
        path = "Cinemati\\" + name + ".CIN";
    }
    MMI::MMIFILE f(0x10000);
    // (`level` for the common file too: a PC install's level imported from a PS2 install reads both PS2 files)
    const bool ps2Import = level && fsw::pc::installed() && fsw::pc::ps2Level(level);
    const bool pc = fsw::pc::installed() && !ps2Import;
    if (pc) {
        std::string file = common ? "common" : level ? level : "";
        path = "Cinematics/" + pc::levelName(file) + ".cin";
    }
    if (!(pc          ? f.OpenNative(fsw::pc::filePath(path))
          : ps2Import ? f.OpenNative(fsw::pc::ps2Path(path))
                      : f.Open(path.c_str(), "rb"))) {
        (common ? m_common : m_level) = CinFile{};
        MMI::BootLog("CCinematicManager::CacheCinFiles: %s: not found", path.c_str());
        return false;
    }
    std::vector<uint8_t> data(size_t(std::max(0, f.GetFileSize())));
    const int got = data.empty() ? 0 : f.Read(data.data(), int(data.size()));
    const bool ok = got == int(data.size()) && CacheCinData(common, data.data(), data.size(), pc);
    if (ok && !common) UnifyCinema(m_level);
    MMI::BootLog("CCinematicManager::CacheCinFiles: %s: %zu cinematics%s", path.c_str(),
                 (common ? m_common : m_level).entries.size(), ok ? "" : " (bad file)");
    return ok;
}

// CCinematic::Load 0x17a6b8 (the rows this port plays: actor, anim, sound, block; see the header)
bool CCinematicManager::Load(const std::string& csv, bool placeCast, ZeroWorld* world) {
    m_elements.clear();
    m_hasCamera = false;
    m_namedCast.clear();  // (CList +0x24 RemoveAll)
    const auto rows = ParseCsv(csv);
    if (rows.empty() || rows[0].empty() || rows[0][0].empty()) return false;
    size_t r = 0;
    if (rows[0].size() > 1 && CalcStrCRC(rows[0][1].c_str()) == CalcStrCRC("CAST")) {
        // Both Chapter 4 parking lot entries continue the cast on
        // subsequent rows. Columns 0 and 1 are reserved on each row.
        for (; r < rows.size() && !rows[r].empty(); ++r) {
            if (!placeCast) continue;
            const auto& row = rows[r];
            for (size_t i = 2; i + 1 < row.size() && !row[i].empty(); i += 2) {
                auto* soldier = FindActor(Lower(row[i]));
                const auto* spawn = script::CScriptManager::Get()->GetSpawnLocator(row[i + 1].c_str());
                if (!soldier || !soldier->human || !spawn) continue;
                script::SetInitialPosition(soldier, spawn->pos);
                script::SetInitialOrientation(soldier, spawn->dir);
                soldier->human->SetIdlePosture(IDLE_STD);
            }
        }
        ++r;
    }
    auto col = [&](size_t row, size_t c) -> std::string {
        return row < rows.size() && c < rows[row].size() ? rows[row][c] : std::string();
    };
    while (r < rows.size()) {
        const std::string actor = col(r, 1);
        if (actor.empty()) break;
        CinemaElement e;
        if (actor[0] == '*') {
            e.wildcard = CalcLowerCRC(actor.c_str() + 1);
        } else if (actor[0] == '&') {
            e.useOtherActor = true;
        } else {
            e.actor = Lower(actor.substr(0, 0x7f));
        }
        // Control rows may leave columns 2 through 4 empty (0x17a6b8).
        using Control = CinemaElement::Control;
        if (e.actor == "pause") e.control = Control::Pause;
        else if (e.actor == "normalmode") e.control = Control::NormalMode;
        else if (e.actor == "cinemamode") e.control = Control::CinemaMode;
        else if (e.actor.find("tr_") != std::string::npos) e.control = Control::Trigger;
        else if (e.actor.find("shake") != std::string::npos) e.control = Control::Shake;
        // a row naming a scene object: its soldier joins the named cast (InsertSoldiersInCastList 0x17b248)
        if (e.control == Control::None && !e.actor.empty())
            if (CAISoldier* named = FindActor(e.actor);
                named && std::find(m_namedCast.begin(), m_namedCast.end(), named) == m_namedCast.end())
                m_namedCast.push_back(named);
        e.anim = col(r, 2);
        if (e.control == Control::Shake) {  // (the level and the time; an empty column reads 0)
            e.shake = float(std::atof(col(r, 2).c_str()));
            e.shakeTime = float(std::atof(col(r, 3).c_str()));
        }
        if (e.anim.empty() && e.control == Control::None) break;
        e.sound = col(r, 3);
        if (e.sound.empty() && e.control == Control::None) break;
        // CCinemaElement 0x179d90. MOVE takes precedence. TRACK binds
        // column 3 to a scene root at load time (FindRootByNameStrStr 0x1a3ac8).
        if (e.anim.find("MOVE") == std::string::npos && e.anim.find("TRACK") != std::string::npos) {
            e.trackNode = -1;
            const auto name = Lower(e.sound);
            if (world && name.find("restore") == std::string::npos) {
                for (const auto& object : CSceneManager::Get()->Objects()) {
                    const char* root = InvertCRC(world->NodeAt(object.node).nameCrc);
                    if (root && Lower(root).find(name) != std::string::npos) {
                        e.trackNode = object.node;
                        break;
                    }
                }
            }
        }
        if (e.sound == "none") e.sound.clear();
        const std::string block = col(r, 4);
        if (block.empty() && e.control == Control::None) break;
        e.block = std::atoi(block.c_str());
        e.sub = (float(std::atof(block.c_str())) - float(e.block)) * 10.0f;
        const auto marker = Lower(col(r, 5));
        if (marker == "begin") e.marker = CinemaElement::Marker::Begin;
        if (marker == "end") e.marker = CinemaElement::Marker::End;
        const std::string cameraView = col(r, 6);
        if (Lower(cameraView) == "pos") {
            auto& shot = e.fixedCamera.emplace();
            auto xyz = [&](size_t start) -> scene::Vec3 {
                return {std::strtof(col(r, start).c_str(), nullptr),
                        std::strtof(col(r, start + 1).c_str(), nullptr),
                        std::strtof(col(r, start + 2).c_str(), nullptr)};
            };
            shot.position = xyz(7);
            shot.lookAt = xyz(11);
            shot.rate = CameraValue(col(r, 14)).value_or(1.0f);
            shot.zoom = CameraValue(col(r, 15)).value_or(0.0f);
            shot.zoomTime = CameraValue(col(r, 16)).value_or(0.0f);
        } else {
            e.cameraView = cameraView;
            e.cameraReference = col(r, 7);
            e.cameraFollow = col(r, 8);
            const std::string zoom = col(r, 9);
            e.zoom = Lower(zoom) == "dist" ? std::optional<float>(-1.0f) : CameraValue(zoom);
            e.zoomTime = CameraValue(col(r, 10));
            e.height = CameraValue(col(r, 11));
            e.tilt = CameraValue(col(r, 12));
        }
        // FindActorFromString 0x17a4e8 marks even unresolved selectors.
        // A zoom or height value on its own does not arm a reset.
        m_hasCamera |= e.fixedCamera.has_value() || !e.cameraView.empty() ||
                       !e.cameraReference.empty() || !e.cameraFollow.empty();
        m_elements.push_back(std::move(e));
        // the next non-empty row; a row with a name in column 0 starts the next cinematic
        ++r;
        while (r < rows.size() && rows[r].empty()) ++r;
        if (r >= rows.size() || !col(r, 0).empty()) break;
    }
    return true;
}

// 0x17e520
bool CCinematicManager::StartCinematic(CAISoldier* actor, uint32_t crc, bool placeCast, bool cine, CAISoldier* other,
                                       float timeScale, bool p7, bool queue, bool invincible, CinemaPlayFlags flags) {
    if (!done || current != 0) {
        if (queue) {
            // AddToQueue (a "unique" one, param 7, is not queued twice)
            if (p7)
                for (const Queued& q : m_queue)
                    if (q.crc == crc) return false;
            m_queue.push_back({actor, crc, placeCast, cine, other, timeScale, p7, invincible, flags});
        } else if (killOnStart) {
            Kill();
            m_queue.insert(m_queue.begin(), {actor, crc, placeCast, cine, other, timeScale, p7, invincible, flags});
            return true;
        }
        return false;
    }
    // 0x17e520 resolves "name : n" only when dequeued for playback.
    // The suffix is a single zero-based character, even for a count of one.
    if (const char* name = InvertCRC(crc)) {
        if (const char* separator = std::strstr(name, " : ")) {
            const auto count = uint32_t(std::strtoul(separator + 3, nullptr, 10));
            std::string variant(name, separator);
            variant += char('0' + CRandomManager::Get()->GetCameraRand()->GetRand(count));
            crc = CalcStrCRC(variant.c_str());
        }
    }
    const CinFile& t = (!p7 && useCommon) ? m_common : m_level;
    for (const CinEntry& e : t.entries) {
        if (e.crc != crc) continue;
        m_entry = &e;
        m_aid.clear();
        m_blockActors.clear();
        m_arrivals.clear();
        m_cast.clear();
        if (!Load(e.csv, placeCast, actor && actor->body ? actor->body->world : CHUDCmd::Get()->world)) return false;
        current = crc;
        MMI::BootLog("cinematic: start %s (%08x) scale %.2f v=%u", InvertCRC(crc) ? InvertCRC(crc) : "?", crc, double(timeScale),
                     unsigned(MMI::BOLTVBlankCount));
        CPhysicsManager::SetTimeScale(timeScale);
        // CCinematic::Play: the actor, the elements from the first, done cleared
        slowMotion = actor && actor->IsDeadOrKnockedOut() && timeScale < 1.0f;
        m_paused = m_resume = m_killRequested = false;
        m_next = 0;
        m_timeLeft = 0;
        m_block = 0;
        m_subTime = 0;
        m_skipToEnd = m_subWaiting = false;
        m_firstCameraTarget = true;
        m_cameraHeight = m_cameraTilt = 0.0f;
        m_ctrl.reset();
        m_actor = actor;
        m_otherActor = other;
        m_blockSpeakers.clear();
        done = false;
        // Play 0x17b320 locks the root team first. SetCineractiveMode then
        // overrides the three player teams, leaving other teams locked.
        m_resetCamera = flags.resetCamera;
        killOnStart = flags.interruptible;
        if (!flags.skipTeamLock && actor && actor->team) actor->team->SetSelfPreservationLockoutDeep(true);
        invincibleCast = invincible;
        SetCineractiveMode(cine);
        return true;
    }
    return false;
}

// 0x17f118
void CCinematicManager::Update(float dt) {
    if (done && current == 0) return;
    if (!done) UpdateCinematic(dt);
    if (!done) return;
    MMI::BootLog("cinematic: end %s v=%u", InvertCRC(current) ? InvertCRC(current) : "?", unsigned(MMI::BOLTVBlankCount));
    slowMotion = false;
    SetCineractiveMode(false);
    CAIVOManager::Get()->SetEnabled(true);  // +0x40 |= 1
    current = 0;
    killOnStart = false;
    m_actor = nullptr;
    m_otherActor = nullptr;
    m_blockSpeakers.clear();
    if (!m_queue.empty()) {
        const Queued q = m_queue.front();
        m_queue.erase(m_queue.begin());
        StartCinematic(q.actor, q.crc, q.placeCast, q.cineractive, q.other, q.timeScale, q.p7, false, q.invincibleCast, q.flags);
    }
}

// 0x17e928: a slowed casualty cinematic preserves the current orders and ambient VO.
void CCinematicManager::SetCineractiveMode(bool on) {
    // 0x17e928 runs its whole body on every call (StartCinematic, the scene's NORMALMODE / CINEMAMODE rows, the end
    // of every scene in Update 0x17f118 and the constructor): a call with the mode unchanged repeats every step
    auto* ai = CAIManager::Get();
    auto* voice = CAIVOManager::Get();
    coop::ForEachView([&] { CHUDCmd::Get()->SetCineractiveMode(on); });
    cineractive = on;  // +0x50
    // the lockout of Alpha 0x61404271, Bravo 0x65815fc6 and 0x68c2791f (when it exists)
    for (const uint32_t crc : {0x61404271u, 0x65815fc6u, 0x68c2791fu})
        if (auto* team = ai->GetTeamByCRC(crc)) team->SetSelfPreservationLockoutDeep(on);

    // on and not slowed (+0x3d): the actor's team kills its actions (vtable slot 0x74 (1, 0, 0) and
    // CHUDCmd::CinemaTeamKillActions 0x1f37d8) and the ambient VO stops (CAIVOManager +0x40 bit 0; Update 0x17f118
    // turns it on again when the scene completes, not this function)
    if (on && !slowMotion) {
        if (m_actor && m_actor->team) {
            ai->KillTeamActions(m_actor->team);
            const int ui = UIGetTeamID(m_actor->team);
            if (ui != 0) coop::ForEachView([&] { CHUDCmd::Get()->teamFlags[ui] &= ~1u; });
        }
        voice->SetEnabled(false);
    }

    // the role characters (FindCharacterIDByRole 4, 2, 1, 3 of the three fire teams): +0x98 bits 34 and 18 = !on;
    // CHumanScript::SetInvincibility(on) unless the scene is slowed (+0x3d) or was started without +0x68
    constexpr uint64_t kRoleFlags = (1ull << 34) | (1ull << 18);
    for (const uint32_t team : {0x61404271u, 0x65815fc6u, 0x68c2791fu})
        for (const int role : {4, 2, 1, 3})
            if (auto* soldier = script::FindCharacterByRole(role, team)) {
                if (on) soldier->flags98 &= ~kRoleFlags;
                else soldier->flags98 |= kRoleFlags;
                if (!slowMotion && invincibleCast && soldier->body) soldier->body->invincible = on;
            }
    // the soldiers the scene's rows name (CCinematic +0x24, InsertSoldiersInCastList 0x17b248 from Load):
    // +0x98 bits 34 and 16 = !on
    constexpr uint64_t kNamedFlags = (1ull << 34) | (1ull << 16);
    for (CAISoldier* soldier : m_namedCast) {
        if (on) soldier->flags98 &= ~kNamedFlags;
        else soldier->flags98 |= kNamedFlags;
    }
    // CScript::EnableBorders(1, s_DefaultMovieColor) / DisableBorders(1): the bars slide in / out
    script::CScript::SetBorders(on);
    // 0x17e928 checks both flags on every call, including NORMALMODE
    // inside the scene and the initial mode before the first row plays.
    if (!on && m_resetCamera && m_hasCamera) ResetCamera(true);
}

// CCinematic::Update 0x17b480, positional and actor-relative camera controls.
void CCinematicManager::ApplyCamera(const CinemaElement& e) {
    auto& cameras = *CCameraManager::Get();
    if (e.fixedCamera) {
        const auto& shot = *e.fixedCamera;
        if (shot.rate == -1.0f) return;
        cameras.BlendCamMoveTo(shot.position, shot.lookAt, shot.rate, shot.zoom, shot.zoomTime, !m_fixedCamera);
        m_fixedCamera = m_cameraChanged = true;
        m_firstCameraTarget = false;  // Update 0x17c2c8, a POS row consumes the initial cut (+0x39)
        return;
    }
    if (e.cameraView.empty() && e.cameraReference.empty() && e.cameraFollow.empty() &&
        !e.zoom && !e.height && !e.tilt) return;

    auto& camera = *cameras.Main();
    ZeroWorld* world = m_actor && m_actor->body ? m_actor->body->world : CHUDCmd::Get()->world;
    auto find = [&](const std::string& selector) -> int {
        if (!world || selector.empty()) return -1;
        if (selector[0] == '*') {
            if (!m_actor) return -1;
            const MVOMacroEvent event{0, m_actor->team, m_actor, nullptr, {}};
            const auto actors = CAIVOSubscriber::BuildWildcardSoldierList(event, CalcLowerCRC(selector.c_str() + 1));
            if (actors.empty() || !actors.front()->body || actors.front()->body->world != world) return -1;
            return actors.front()->body->node;
        }
        return FindSceneObject(*world, selector);
    };

    bool returnsToMain = false;
    if (m_firstCameraTarget && !e.cameraReference.empty()) {
        const int reference = find(e.cameraReference);
        if (reference >= 0 && (reference != camera.reference || reference != camera.viewed)) {
            camera.CutTo(*world, reference);
            m_cameraRetargeted = true;
        }
        returnsToMain = reference >= 0;
        m_firstCameraTarget = false;
    } else {
        const int viewed = find(e.cameraView);
        if (viewed >= 0) {
            camera.SetViewedObject(*world, viewed, true);
            m_cameraRetargeted = true;
            m_firstCameraTarget = false;
            returnsToMain = true;
        }
        const int reference = find(e.cameraReference);
        if (reference >= 0) {
            camera.SetReferenceObject(*world, reference, true);
            m_cameraRetargeted = true;
            m_firstCameraTarget = false;
            returnsToMain = true;
        }
    }

    const int follow = find(e.cameraFollow);
    const bool changeFollow = follow >= 0 || Lower(e.cameraFollow) == "restore";
    if (changeFollow) {
        camera.SetFollowObject(follow, follow >= 0 ? 5.0f : 0.0f);
    }
    if (e.zoom) {
        float zoom = *e.zoom;
        float duration = e.zoomTime.value_or(0.5f);
        if (zoom == -1.0f) {
            const int target = find(e.cameraView);
            if (target >= 0) {
                const auto offset = world->World(target).Translation() - cameras.CurrentMatrix().Translation();
                zoom = std::max(1.0f, 0.5f * std::sqrt(scene::Dot(offset, offset)));
            } else {
                zoom = 1.0f;
            }
        }
        if (zoom == kRestoreCameraValue || duration == kRestoreCameraValue) zoom = duration = 0.0f;
        camera.SetCinematicZoom(zoom, duration);
    }
    if (e.height || e.tilt) {
        m_cameraHeight = e.height.value_or(m_cameraHeight);
        m_cameraTilt = e.tilt.value_or(m_cameraTilt);
        if (m_cameraHeight == kRestoreCameraValue || m_cameraTilt == kRestoreCameraValue) {
            m_cameraHeight = m_cameraTilt = 0.0f;
            camera.RestoreLookatOffsets();
            camera.SetVerticalOffset(0.0f, 1.0f);
        } else {
            camera.SetVerticalOffset(m_cameraHeight, 0.0f);
            camera.SetLookatOffsets(0.0f, m_cameraTilt);
        }
    }
    // Update 0x17be84..0x17c2c8 clears +0x55 on a target or follow change.
    // Zoom and offsets adjust the main camera without ending the fixed shot.
    if (m_fixedCamera && (returnsToMain || changeFollow)) {
        cameras.BlendCamBackToMain();
        m_fixedCamera = false;
    }
    m_cameraChanged |= m_cameraRetargeted || changeFollow ||
                       e.zoom.has_value() || e.height.has_value() || e.tilt.has_value();
}

// CCinematicManager::ResetCameraValues 0x17f258.
void CCinematicManager::ResetCamera(bool restoreView) {
    CPhysicsManager::SetTimeScale(1.0f);
    if (!restoreView && !m_cameraChanged) return;
    auto& cameras = *CCameraManager::Get();
    auto& camera = *cameras.Main();
    if (restoreView) {
        const CAISoldier* viewed = CHUDCmd::Get()->viewed;
        const CHuman* body = viewed ? viewed->body : nullptr;
        if (body && body->world && body->node >= 0 &&
            (body->node != camera.viewed || body->node != camera.reference)) {
            camera.SwitchViewTo(*body->world, body->node, 4);
        }
    }
    camera.SetFollowObject(-1, 0.0f);
    camera.SetCinematicZoom(0.0f, 0.0f);
    camera.RestoreLookatOffsets();
    camera.SetVerticalOffset(0.0f, restoreView ? 1.0f : 0.0f);
    if (m_fixedCamera) cameras.BlendCamBackToMain();
    m_cameraChanged = m_cameraRetargeted = m_fixedCamera = false;
}

// CCinematic::Kill 0x17d890 only requests cancellation. Script queries
// still see the current scene until the next cinematic update.
void CCinematicManager::Kill() {
    if (!done) m_killRequested = true;
}

void CCinematicManager::Complete() {
    done = true;  // +0x50 |= 0x100 (MCinematicComplete to the scripts: no ported trigger listens to it)
    // Both exits of Update 0x17b480 release the current team, even after a pickup.
    if (m_actor && m_actor->team) m_actor->team->SetSelfPreservationLockoutDeep(false);
}

namespace {
// 0x17d280. Re-evaluate the approach from the downed actor's current pose after each path.
bool MoveAid(CAISoldier& helper, CAISoldier& patient) {
    auto* body = patient.human;
    if (!helper.human || !body || helper.IsDeadOrKnockedOut()) return true;
    if (!helper.IsFinished() || !helper.human->IsIdle()) return false;
    if (helper.IsCarrying() || body->carrier) return true;
    // Wait for SetBonesToRB to signal readiness. The paired track above
    // can already have retired the patient's physics by the next poll.
    if (!body->ragdoll.CarryReady()) return false;
    auto axis = body->GetHeadPos() - patient.GetFeetPos();
    axis.y = 0;
    const auto facing = scene::Normalize(axis);
    const script::CSpawnLocator dest{patient.GetWorldPos() - facing * 1.73495f, facing};
    if (!CAISoldier::CloseToPoint(helper.GetFeetPos(), dest.pos, 0.1f)) {
        script::MoveAndPath(&helper, &dest, MOVE_RUN, IDLE_STD);
    } else if (helper.human->PickUpForCinema(*body)) {
        helper.SetStopPosture(IDLE_KNL_CARRY, false, true);
    }
    return false;
}

// CCinematic::DropBody 0x17d158, CAISoldierDropAction 0x25c308 / 0x25c398.
// The actor owns the sequence even when the movie finishes first.
class CAISoldierDropAction final : public CAISequenceAction {
public:
    bool Setup(CAISoldier& helper) {
        if (!helper.IsCarrying() || !CAISequenceAction::Setup({&helper, nullptr}, 0, 0)) return false;
        patient = helper.human->carried;
        cflags |= 2;
        return true;
    }
    void Finish(bool cancelled) override {
        if (started && actor.soldier && actor.soldier->human) actor.soldier->human->dropping = false;
        CAISequenceAction::Finish(cancelled);
    }
    bool Update(float dt) override {
        if (!CAISequenceAction::Update(dt)) return false;
        auto& helper = *actor.soldier;
        auto* h = helper.human;
        if (helper.IsDeadOrKnockedOut() || !h || h->carried != patient) {
            Finish(true);
        } else if (!started) {
            started = h->LowerBody("sld1_carrySecure_toStd_W");
            if (started) {
                h->dropping = true;
                helper.SetStopPosture(IDLE_STD, false, false);
            } else Finish(true);
        } else if (h->IsIdle()) {
            patient->carrier = nullptr;
            h->carried = nullptr;
            Finish(false);
        }
        return !Finished();
    }
private:
    CSoldier* patient = nullptr;
    bool started = false;
};
}  // namespace

// CCinematic::Update 0x17b480 (the speech rows)
void CCinematicManager::UpdateCinematic(float dt) {
    // 0x17b480 checks the kill request before pause and block waits.
    if (m_killRequested) {
        if (killOnStart)
            for (CAISoldier* s : m_cast) s->SetStopPosture(IDLE_KNL, false, true);
        Complete();
        return;
    }
    if (m_paused) {
        if (!m_resume) return;
        m_paused = m_resume = false;
    }
    if (0.0f < m_timeLeft) {
        m_timeLeft -= dt;
        if (m_timeLeft < 0.0f) m_timeLeft = 0.0f;
    }
    // 0x17b4f0. The MOVE_AID helpers are polled on every update, also while
    // a voice of the block or a sub-block delay is still running.
    if (m_next > 0) std::erase_if(m_aid, [](const Aid& a) { return MoveAid(*a.helper, *a.patient); });
    // CCinematic clears the completed block's cast before advancing to the next block.
    if (m_next > 0 && !m_subWaiting) {
        // 0x17b988..0x17baec. A busy actor holds the block, but another
        // actor can already start its arrival animation while the block waits.
        bool waiting = 0.0f < m_timeLeft || !m_aid.empty();
        const auto busy = [](CAISoldier* s) {
            return (s->actorFlags & 2) && CAIOratorManager::Get()->For(s)->Busy(FLT_MAX);
        };
        for (CAISoldier* s : m_blockSpeakers)
            if (!s->IsDeadOrKnockedOut() && busy(s)) waiting = true;
        const auto moving = [&](CAISoldier* s) {
            return (s->actorFlags & 2) && (busy(s) || !s->IsFinished() ||
                (s->body && !s->body->IsIdle() && !s->body->IsCustomIdle()));
        };
        for (CAISoldier* s : m_blockActors)
            if (!s->IsDeadOrKnockedOut() && moving(s)) waiting = true;
        // AddToSoldierList 0x17d0c8 prepends. PAL checks the standing idle
        // on every poll and does not wait for the newly queued suffix here.
        for (auto it = m_arrivals.rbegin(); it != m_arrivals.rend(); ++it) {
            auto* s = it->first;
            if (s->body && !s->IsDeadOrKnockedOut() && !moving(s) && s->body->IsIdle(IDLE_STD))
                m_entry->QueueAnimation(*s->body, it->second.c_str());
        }
        if (waiting) return;
        m_blockActors.clear();
        m_arrivals.clear();
        m_blockSpeakers.clear();
    }
    if (m_next >= m_elements.size()) {
        Complete();
        return;
    }
    while (m_next < m_elements.size()) {
        const CinemaElement& e = m_elements[m_next];
        // Each control consumes its own update before the block timing check.
        using Control = CinemaElement::Control;
        if (e.control == Control::Shake) {
            // CCinematic::Update 0x17b480 (a row's +0x384 level other than -1, before its block check; the row takes no
            // update of its own): without a time CImpactCamFX::Begin(level) on the main camera (+0x190) and the blend
            // camera (+0x148), else both cameras' linear vibration (+0x354 / +0x100) toward the level in that time.
            // The main camera's picture shakes by its own physics; the blend camera's level is VisUpdate's vibration.
            auto* cameras = CCameraManager::Get();
            MMI::BootLog("cinema: shake %.3f %.2fs v=%u", double(e.shake), double(e.shakeTime), unsigned(MMI::BOLTVBlankCount));
            if (e.shakeTime == 0.0f) {
                cameras->Main()->impact.Begin(e.shake);
                cameras->Blend()->ExplosionEffect(e.shake);
            } else {
                auto* main = cameras->Main();
                HUDLinearSetup(main->hudShake, e.shake, main->hudShakeTarget, main->hudShakeRate, e.shakeTime);
                cameras->Blend()->LinearVibe(e.shake, e.shakeTime);
            }
            ++m_next;
            continue;
        }
        if (e.control != Control::None) {
            ++m_next;
            if (e.control == Control::Pause) m_paused = true;
            else if (e.control == Control::Trigger)
                script::CScriptManager::Get()->SetManualTrigger(Lower(e.anim) != "false", CalcStrCRC(e.actor.c_str()));
            else SetCineractiveMode(e.control == Control::CinemaMode);
            return;
        }
        // CCinematic::Update 0x17b480 checks controls before the skip bit.
        // Consume ordinary rows through END without their timing or cameras.
        if (m_skipToEnd) {
            if (e.marker == CinemaElement::Marker::End) m_skipToEnd = false;
            ++m_next;
            continue;
        }
        if (m_block < e.block) break;
        m_subTime += dt;
        if (m_subTime < e.sub) {
            m_subWaiting = true;
            return;
        }
        m_subWaiting = false;
        ApplyCamera(e);
        if (e.actor == "sound") {
            // CCinematic::Update 0x17b480: a SOUND row plays its cue (the AI random as the parameter) in 2D, or, when
            // the anim column (+0x8c) names an object or a spawn locator, on a Get3DSource parented to that object
            // (or at the locator) that is released at once (CSoundEngine::PlayOnReleased3DSource)
            if (!e.sound.empty()) {
                auto* sound = CSoundEngine::Get();
                if (e.anim.empty() || Lower(e.anim) == "none") {
                    sound->Play(CalcStrCRC(e.sound.c_str()), CRandomManager::Get()->GetAIRand()->GetRandFloat());
                } else {
                    ZeroWorld* world = m_actor && m_actor->body ? m_actor->body->world : CHUDCmd::Get()->world;
                    const int object = world ? FindSceneObject(*world, e.anim) : -1;
                    scene::Vec3 at{};  // (an unparented source keeps the position Reset gave it)
                    if (object >= 0) at = world->World(object).Translation();
                    else if (const auto* l = script::CScriptManager::Get()->GetSpawnLocator(e.anim.c_str())) at = l->pos;
                    sound->PlayOnReleased3DSource(CalcStrCRC(e.sound.c_str()),
                                                  CRandomManager::Get()->GetAIRand()->GetRandFloat(), at);
                }
            }
        } else {
            // CCinematic::Update resolves wildcard speakers at the block's execution time, even for silent rows.
            std::vector<CAISoldier*> speakers;
            if (e.useOtherActor && m_otherActor) {
                speakers.push_back(m_otherActor);
            } else if (e.wildcard && m_actor) {
                const MVOMacroEvent event{0, m_actor->team, m_actor, nullptr, {}};
                speakers = CAIVOSubscriber::BuildWildcardSoldierList(event, e.wildcard);
            } else if (!e.actor.empty() && e.actor != "shake") {
                if (CAISoldier* s = FindActor(e.actor)) speakers.push_back(s);
            }
            for (CAISoldier* s : speakers)
                if (std::find(m_cast.begin(), m_cast.end(), s) == m_cast.end()) m_cast.push_back(s);
            // CCinematic::Update 0x17c890. A posture or custom-animation row (the element's +0x8c: the anim
            // column unless it is "none" or a MOVE / TRACK row) first kills each speaker's actions
            // (CAISoldier::KillActions(true, 0, false): a soldier's static cover fire ends here), and the row is held
            // until every speaker is finished (an atomic action survives the kill). Speakers that are out
            // (CAIActor::IsOut: dead or knocked out) take no part in any row.
            const bool postureRow = !e.anim.empty() && Lower(e.anim) != "none" &&
                                    e.anim.find("MOVE") == std::string::npos && !e.trackNode;
            // An out speaker on BEGIN sets bit 9 and leaves this row at
            // the head until the following update (0x17c7fc).
            if (std::erase_if(speakers, [](CAISoldier* s) { return s->IsDeadOrKnockedOut(); }) &&
                e.marker == CinemaElement::Marker::Begin) {
                m_skipToEnd = true;
                return;
            }
            if (postureRow) {
                for (CAISoldier* s : speakers) s->KillActions(true, nullptr, false);
                for (CAISoldier* s : speakers)
                    if (!s->IsFinished()) return;
            }
            // CCinemaElement 0x179d90 splits at the first space or colon.
            const bool movement = e.anim.find("MOVE") != std::string::npos;
            const auto split = e.anim.find_first_of(movement ? " :" : " ");
            const auto move = e.anim.substr(0, split);
            const auto addMover = [&](CAISoldier* s) {
                m_blockActors.push_back(s);
                if (split != std::string::npos && split + 3 < e.anim.size())
                    m_arrivals.emplace_back(s, e.anim.substr(split + 3));
            };
            // CCinematic::Update 0x17b480: a row with a name (the sound column) and no move type also gives each
            // speaker an oration of that name (a missing cue keeps the orator busy for 1 s), the seat rows too.
            const auto voice = [&] {
                // CCinematic::Update 0x17b480. A voice can accompany a
                // posture change. Movement rows use this field for their
                // destination or patient instead.
                if (!e.sound.empty() && !movement &&
                    !script::CScriptManager::Get()->GetSpawnLocator(e.sound.c_str())) {
                    // CCinematic::Update 0x17cd78. A voice without a scene actor
                    // (including Report) uses the bank directly, without stress variants.
                    if (speakers.empty() && !e.actor.empty() && e.actor != "shake") {
                        const auto name = SpeechCueName(e.actor, e.sound);
                        const auto cue = CalcLowerCRC(name.c_str());
                        auto* audio = CSoundEngine::Get();
                        if (audio->CheckCueExistance(cue)) {
                            m_ctrl = audio->PlayControlled(cue, CRandomManager::Get()->GetAIRand()->GetRandFloat(), true);
                            if (m_ctrl) {
                                lastCue = name;
                                m_timeLeft = lastLength = m_ctrl->length;
                                HUDSubtitles.AddSubtitle(CalcStrCRC("Subtitles.Report"), int(m_ctrl->soundIndex), lastLength);
                                MMI::BootLog("cinema: %s %.2fs", name.c_str(), double(lastLength));
                            }
                        }
                    }
                    for (CAISoldier* s : speakers) {
                        const std::string cue = CAIOrator::ChooseStressedCue(e.sound, s);
                        CAIOrator* o = CAIOratorManager::Get()->For(s);
                        o->AddOration(cue, 1.0f);
                        m_blockSpeakers.push_back(s);
                        lastCue = o->lastCue;
                        lastLength = o->timeLeft;
                    }
                }
            };
            // 0x17b988: the next block waits for the speakers of a row with a custom animation (+0x8c, here the seat)
            // while they talk, are not idle or have actions, so the moves after the humvee exits start once the last
            // exit clip has ended (Chapter 9's intro)
            const auto seatRow = [&] {
                voice();
                m_blockActors.insert(m_blockActors.end(), speakers.begin(), speakers.end());
            };
            // CMissionScript::EnterExitHumvee 0x2e53f0 schedules the passenger
            // exit independently of the dialogue. Sample the moving seat on expiry.
            if (CalcLowerCRC(move.c_str()) == kPassengerExit) {
                for (auto* s : speakers) {
                    const float delay = CRandomManager::Get()->GetMissionRand()->GetRandFloat() * 3;
                    script::CScriptManager::Get()->CreateScriptAction(nullptr,
                        script::ActionCRC("CMissionScript::OnEnterExitHumvee"),
                        [this, scene = current, name = s->name, vehicle = CalcStrCRC(e.sound.c_str())] {
                            if (scene != current || !m_entry) return 0;
                            PassengerExit(*m_entry, name, vehicle);
                            return 0;
                        }, script::CreateTrigger<script::CTimerTrigger>(delay, false, true, false));
                }
                seatRow();
                ++m_next;
                continue;
            }
            // CCinematic::Update 0x1012da90 searches inside the locator.
            // The PAL names can end in digits and PC also uses mixed case.
            const bool enter = Lower(move).find("_enter") != std::string::npos;
            if (enter || move.find("_EXIT") != std::string::npos) {
                // CMissionScript::EnterExitHumvee 0x2e53f0. The row does not wait for the soldier. An exit
                // starts after a random 0..3 s (LB_EXIT and LB2_EXIT 1.5 s); an enter walks to the seat
                // locator and starts once the soldier is idle again, its seat's dummy hidden meanwhile.
                std::string vehicleName = e.sound;
                if (Lower(vehicleName).find("_inst") == std::string::npos) vehicleName += "_inst";
                const uint32_t vehicle = CalcStrCRC(vehicleName.c_str());
                const uint32_t seat = CalcStrCRC(move.c_str());
                const bool exit = Lower(move).find("enter") == std::string::npos &&
                                  Lower(move).find("getin") == std::string::npos;
                for (auto* s : speakers) {
                    if (!s->human) continue;
                    s->human->vehicle = vehicle;
                    // (the mission script's action: it outlives the cinematic)
                    const auto run = [name = s->name, vehicle, seat] {
                        OnEnterExitHumvee(name, vehicle, seat);
                        return 0;
                    };
                    const auto action = script::ActionCRC("CMissionScript::OnEnterExitHumvee");
                    if (exit) {
                        const bool fixed = Lower(move) == "lb_exit" || Lower(move) == "lb2_exit";
                        const float r = fixed ? 0.5f : CRandomManager::Get()->GetMissionRand()->GetRandFloat();
                        script::CScriptManager::Get()->CreateScriptAction(nullptr, action, run,
                            script::CreateTrigger<script::CTimerTrigger>(r * 3, false, true, false));
                        continue;
                    }
                    auto* prop = CPropManager::Get()->FindGenericProp(vehicle);
                    const int node = prop && prop->world && prop->node >= 0 ? prop->world->Find(prop->node, seat) : -1;
                    if (node < 0) continue;
                    const auto matrix = prop->world->World(node);
                    const script::CSpawnLocator dest{matrix.Translation(), matrix.Row(2)};
                    script::MoveAndPath(s, &dest, MOVE_WLK, IDLE_STD);
                    script::CScriptManager::Get()->CreateScriptAction(nullptr, action, run,
                        !script::CreateTrigger<script::CBusyTrigger>(s) && script::CreateTrigger<script::CIdleTrigger>(s));
                    s->human->SetDummyVisible(false, seat);
                }
                seatRow();
                ++m_next;
                continue;
            }
            if (move == "TEAM_MOVE") {
                // CCinematic::Update 0x17b480, CScript::TeamMove 0x2ea928.
                // A buddy leader still moves the whole parent fire team.
                const auto* dest = script::CScriptManager::Get()->GetSpawnLocator(e.sound.c_str());
                auto* ai = CAIManager::Get();
                for (auto* s : speakers) {
                    if (!dest || !s->team) continue;
                    auto* team = ai->GetTeamByCRC(s->team->IsAlpha() ? kTeam0 : kTeam1);
                    if (!team) continue;
                    ai->KillTeamActions(team);
                    CAIManager::ActionData order{};
                    order.pos = dest->pos;
                    order.flags = 1;
                    ai->SetupAction(team, &order);
                    for (auto* member : team->soldiers) addMover(member);
                }
                ++m_next;
                continue;
            }
            if (move == "MOVE_AID") {
                if (!e.sound.empty()) {
                    auto* patient = script::FindEntityByName(e.sound.c_str());
                    for (auto* s : speakers)
                        if (patient && patient != s && !MoveAid(*s, *patient)) m_aid.push_back({s, patient});
                }
            } else if (move == "MOVE_DROP") {
                for (auto* s : speakers) {
                    auto action = std::make_unique<CAISoldierDropAction>();
                    if (action->Setup(*s)) CAIManager::Get()->AddAction(std::move(action), true);
                }
            } else if (movement) {
                // GetSoldierMove 0x17a3e0. The two rush names select different
                // rows. MoveAndPath 0x17d8a0 always ends in posture zero.
                const auto* dest = script::CScriptManager::Get()->GetSpawnLocator(e.sound.c_str());
                const auto key = CalcLowerCRC(move.c_str());
                const int gait = key == 0x74487fb1 ? int(MOVE_RSH_LOW) :  // MOVE_RSH
                                 key == 0xef746c70 ? int(MOVE_RSH) :      // MOVE_RSH_SIGHT
                                 key == 0x4938d014 ? int(CCivilian::CoverRun) :
                                 key == 0x8b188da5 ? int(MOVE_RUN) : int(MOVE_WLK);
                for (CAISoldier* s : speakers) {
                    script::MoveAndPath(s, dest, gait, IDLE_STD);
                    addMover(s);
                }
            }
            if (postureRow && m_entry) {
                for (auto* s : speakers) {
                    // 0x179d90 leaves +0x194 zero even for radio rows. The
                    // normal action and animation wait (0x17ba04) holds the
                    // block through transitions while the actor stays active.
                    if (s->body) m_entry->QueueAnimation(*s->body, e.anim.c_str());
                    if (Lower(e.anim) != "true") m_blockActors.push_back(s);
                }
            }
            voice();
            if (e.trackNode) {
                for (auto* s : speakers) {
                    s->scanFlags &= ~0x70u;
                    s->scanLookObject = *e.trackNode;
                }
            }
        }
        ++m_next;
    }
    m_subTime = 0;
    ++m_block;
}

bool CCinematicManager::IsDone(uint32_t crc) const {
    if (current == crc) return done;
    for (const Queued& q : m_queue)
        if (q.crc == crc) return false;
    return true;
}

}  // namespace fsw::game
