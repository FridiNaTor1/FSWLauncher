// A save made with one copy of the game goes on with another, as the one of a campaign played together does that the host
// sends: every number in it must stand for the same thing there.
//   th_save_copies_tests save FOLDER [LEVEL [FRAMES]]   plays with FSW_TEST_TH_INSTALL and saves; the level counts the
//                                                       entries of the page Restart
//   th_save_copies_tests load FOLDER                    goes on from there, with the same copy or another
//   th_save_copies_tests both [LEVEL]...                all of that from FSW_TEST_TH_INSTALL to each of FSW_TEST_TH_COPIES
//                                                       (':' between them) and back: the numbers, and the same way on
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <typeinfo>

#include "fswth/gameobject/GameObject.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/Messages.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/physics/CPhysWorld.h"
#include "fswth/physics/character/CCharPhys.h"
#include "fswth/tests/driver.h"
#include "fswth/tests/state_parts.h"

using namespace fswth;
using namespace fswth::driver;

namespace {

// What a number stands for: the class, for an object its name and where it is
struct Thing {
    std::string what, name;
    ZeroVector3 at;
    bool IsSame(const Thing &o) const {
        return what == o.what && (name == o.name || name == "-" || o.name == "-") && (at - o.at).GetLength() < 1.0f;
    }
    std::string Show() const {
        char place[80];
        std::snprintf(place, sizeof place, " %.3f %.3f %.3f ", at.x, at.y, at.z);
        return place + name + " " + what;
    }
};

using Numbers = std::map<uint32_t, Thing>;
Numbers TakeNumbers() {
    Numbers out;
    for (CLoadSave *p = CLoadSave::s_List; p; p = p->_Next) {
        Thing &thing = out[p->GetSaveID()];
        thing.name = "-";
        thing.what = std::string(p->IsOwned() ? "level " : "made ") + typeid(*p).name();
        const auto *obj = dynamic_cast<CGameObject *>(p);
        if (!obj)
            continue;
        thing.at = obj->GetWorldPositionFast();
        // What the parents of a prop are called is each copy's own matter.
        if (obj->GetChild() && obj->GetChild()->GetChild())
            continue;
        char name[16];
        std::snprintf(name, sizeof name, "%08x", static_cast<uint32_t>(obj->id.crc));
        thing.name = name;
    }
    return out;
}

// The people who have a level of detail without a picture: the PS2 has no middle one, so the next takes its place
int PeopleUnseen() {
    const auto HasPicture = [](const ZeroObject *pObject, const auto &self) -> bool {
        if (pObject->_pMesh && pObject->_pMesh->_paPrimitives.GetCount())
            return true;
        for (const ZeroObject *pOwn = pObject->GetChild(); pOwn; pOwn = pOwn->GetSibling())
            if (pOwn->_Flags & ZeroObject::FLAG_OWN && self(pOwn, self))
                return true;
        return false;
    };
    int people = 0, unseen = 0;
    for (auto *n = CPhysicsManager::Get()._pPhysWorld->_CCList.GetFirst(); n; n = n->GetNext()) {
        const CHuman &human = *n->info->_pOwner;
        bool bSeen = human._pLod1 && human._pHeadLod1;
        for (const ZeroObject *pLod : {human._pLod1, human._pLod2, human._pLod3, human._pHeadLod1, human._pHeadLod2, human._pHeadLod3,
                     human._pGunLod1, human._pGunLod2, human._pShadowLod1, human._pShadowLod2})
            bSeen = bSeen && (!pLod || HasPicture(pLod, HasPicture));
        people++, unseen += !bSeen;
    }
    std::printf("people %d, unseen %d\n", people, unseen);
    return unseen + !people;
}

#ifndef _WIN32
// Each copy needs a program of its own.
int Both(const char *program, int argc, char **argv) {
    const char *first = std::getenv("FSW_TEST_TH_INSTALL"), *others = std::getenv("FSW_TEST_TH_COPIES");
    if (!first || !others) {
        std::puts("FSW_TEST_TH_INSTALL and FSW_TEST_TH_COPIES are not set");
        return 77;
    }
    const std::string one = first;
    const auto run = [&](const std::string &install, const std::string &arguments) {
        std::printf("%s: %s\n", install.c_str(), arguments.c_str());
        std::fflush(stdout);
        setenv("FSW_TEST_TH_INSTALL", install.c_str(), 1);
        return !std::system(("'" + std::string(program) + "' " + arguments).c_str());
    };
    const auto parts = [](const std::string &file) {
        std::ifstream in(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    const std::string folder = NewUserFolder().string(), a = folder + "/a", b = folder + "/b";
    int failures = 0;
    const auto want = [&](bool is, const char *what) {
        if (!is)
            std::printf("FAILED: %s\n", what), failures++;
    };
    for (int i = 0; i < std::max(argc, 1); i++) {
        const std::string level = i < argc ? argv[i] : "8";
        want(run(one, "save '" + a + "' " + level), "a save");
        want(run(one, "load '" + a + "'"), "the save of the same copy");
        const std::string own = parts(a + "/on");
        want(!own.empty(), "nothing to compare with");
        std::istringstream list(others);
        for (std::string other; std::getline(list, other, ':');) {
            want(run(other, "load '" + a + "'"), "the first copy's save with the other");
            want(parts(a + "/on") == own, "it goes on in another way than with the first copy");
            want(run(other, "save '" + b + "' " + level), "a save");
            // (alone each copy speaks its lines in its own time, so this save need not be the same as the first copy's)
            want(run(other, "load '" + b + "'"), "the other copy's own save");
            const std::string its = parts(b + "/on");
            want(run(one, "load '" + b + "'"), "the other copy's save with the first");
            want(!its.empty() && parts(b + "/on") == its, "it goes on in another way than with the other copy");
        }
    }
    std::filesystem::remove_all(folder);
    std::printf("%d failures\n", failures);
    return failures != 0;
}
#endif

}  // namespace

int main(int argc, char **argv) {
#ifndef _WIN32
    if (argc > 1 && !std::strcmp(argv[1], "both"))
        return Both(argv[0], argc - 2, argv + 2);
#endif
    const char *install = Install();
    if (argc < 3) {
        std::puts("save FOLDER [LEVEL [FRAMES]], load FOLDER");
        return 1;
    }
    const bool bLoad = !std::strcmp(argv[1], "load");
    const std::filesystem::path folder = argv[2], user = NewUserFolder();
    const auto copy = std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing;
    int failures = 0;
    std::printf("%s\n", install);
    if (bLoad)
        std::filesystem::copy(folder / "user", user, copy);
    if (!Start(user, {})) {
        std::puts("no start");
        End(1, user);
    }
    if (!bLoad) {
        CProfileManager::Get().SetAllChaptersDone();
        if (!ChooseMission(argc > 3 ? std::atoi(argv[3]) : 5) || !Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A)) {
            std::puts("no mission");
            End(1, user);
        }
        g_Pad.leftY = 30000;
        Frames(argc > 4 ? std::atoi(argv[4]) : 300);
        CSettings::Get().Save(true, false);
        std::filesystem::remove_all(folder);
        std::filesystem::create_directories(folder);
        files::Settle();
        std::filesystem::copy(user, folder / "user", copy);
        if (std::ofstream list(folder / "numbers"); true)
            for (const auto &[id, thing] : TakeNumbers())
                list << id << thing.Show() << '\n';
        // A loaded mission starts with a step of 30 ms
        CReplayManager::Get()._fLockedFramerate = 33.3f;
        Frame();
        const StateParts parts = TakeParts();
        std::ofstream(folder / "parts", std::ios::binary).write(reinterpret_cast<const char *>(&parts), sizeof parts);
        End(0, user);
    }
    if (!Reach(NETSTATE_PLAYMENU, gamepad::A, 1)) {
        std::puts("no play menu");
        End(1, user);
    }
    Frames(30);
    if (!CProfileManager::Get().HasSave() || Selected()) {
        std::puts("nothing to go on with");
        End(1, user);
    }
    Press(gamepad::A, 0);
    for (int i = 0; i < 2000 && State() != NETSTATE_SINGLEPLAYERLOOP; i++)
        Frame(State() == NETSTATE_INTROMOVIE && i % 20 < 3 ? static_cast<int>(gamepad::A) : -1);
    if (State() != NETSTATE_SINGLEPLAYERLOOP) {
        std::printf("not in the mission: %d\n", State());
        End(1, user);
    }
    StateParts then, now = TakeParts();
    std::ifstream(folder / "parts", std::ios::binary).read(reinterpret_cast<char *>(&then), sizeof then);
    for (int i = 0; i < StateParts::COUNT; i++)
        std::printf("%-16s %08x %08x%s\n", StateParts::NAMES[i], then.parts[i], now.parts[i], then.parts[i] == now.parts[i] ? "" : "  other");
    Numbers saved;
    std::ifstream list(folder / "numbers");
    uint32_t id;
    for (Thing thing; list >> id >> thing.at.x >> thing.at.y >> thing.at.z >> thing.name && std::getline(list >> std::ws, thing.what);)
        saved[id] = thing;
    const Numbers have = TakeNumbers();
    int same = 0, other = 0, none = 0;
    for (const auto &[number, thing] : saved) {
        const auto it = have.find(number);
        if (it == have.end()) {
            if (none++ < 12)
                std::printf("%u:%s\n    not here\n", number, thing.Show().c_str());
        } else if (it->second.IsSame(thing)) {
            same++;
        } else if (other++ < 12) {
            std::printf("%u:%s\n    here%s\n", number, thing.Show().c_str(), it->second.Show().c_str());
        }
    }
    std::printf("numbers of the save: %zu; the same thing here %d, another %d, nothing %d; here %zu\n", saved.size(), same, other, none, have.size());
    failures = other + none + PeopleUnseen();
    std::ofstream on(folder / "on", std::ios::binary);
    for (int i = 0; i < 300; i++) {
        Frame();
        const StateParts parts = TakeParts();
        on.write(reinterpret_cast<const char *>(&parts), sizeof parts);
    }
    on.close();
    End(failures, user);
}
