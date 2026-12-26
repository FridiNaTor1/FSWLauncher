// The cinematics: spreadsheets, elements, the manager's queues, saves. --data: every cinematic of every file of
// FSW_TEST_TH_INSTALL; --dump FILE OUT.txt: a file's element trees as tools/th/cinematics.py writes the original's.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <new>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIOrator.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/cinematics/CCinemaElement.h"
#include "fswth/cinematics/CCinemaPlayElement.h"
#include "fswth/cinematics/CCinematic.h"
#include "fswth/cinematics/CEventAnimSetPtr.h"
#include "fswth/cinematics/CIncidentalCinematic.h"
#include "fswth/cinematics/COldCinemaElement.h"
#include "fswth/cinematics/COngoingDialog.h"
#include "fswth/cinematics/eventcinematics/CEventAnimSet.h"
#include "fswth/cinematics/eventcinematics/CVehicleEnterExitCinematic.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/unported_list.h"
#include "fswth/ui/video/film_prompts.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/sound/CSoundEngineXACT.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "fswth/tests/installed.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/CCSVParser.h"

using namespace fswth;

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::cerr << __FILE__ << ":" << __LINE__ << ": " #x "\n"; \
            failures++; \
        } \
    } while (0)

static CIncidentalCinematicSetup *Setup(CRC name, bool bChapter = false) {
    return new CIncidentalCinematicSetup(nullptr, name, false, bChapter, false, false, false, false, false, false,
            false, false, false, -1.0f, false, 0, false);
}

static CCinemaCRCParam Param(const char *text) {
    ZeroStrT<64> string;
    string.Set(text);
    return CCinemaElement::ParseParam(string);
}

static void TestParsing() {
    CCinemaCRCParam param = Param("Root");
    CHECK(param._cParam == CRC("Root") && param._cChildObject == CRC() && !param._bIsWildcard);
    param = Param("*Leader");
    CHECK(param._cParam == CRC("Leader") && param._bIsWildcard);
    param = Param("Truck->door");
    CHECK(param._cParam == CRC("Truck") && param._cChildObject == CRC("door") && !param._bIsWildcard);
    CHECK(Param("<N/A>")._cParam == CRC(0xc9b4a188));  // as the original
    param = Param("2.5");
    CHECK(param._fNum == 2.5f);
    const CCinemaCRCParam copy = param;
    CHECK(copy._cParam == param._cParam && copy._fNum == 2.5f);

    ZeroList<CCinemaParentCRC> parents;
    ZeroStrT<64> names;
    names.Set("first | &second|third");
    CCinemaElement::ParseParentName(names, parents);
    CHECK(parents.GetCount() == 3);
    CHECK(parents.GetFirst()->info._cElement == CRC("first") && !parents.GetFirst()->info._bSkipOnFail);
    CHECK(parents.GetFirst()->next->info._cElement == CRC("second") && parents.GetFirst()->next->info._bSkipOnFail);
    CHECK(parents.GetLast()->info._cElement == CRC("third"));

    CIncidentalCinematic cinematic(Setup(CRC("types")));
    CHECK(cinematic.GetDataType(CRC("animation")) == ANIMATION);
    CHECK(cinematic.GetDataType(CRC("nothing known")) == DIALOG);
}

static void TestOldElement() {
    char cue[] = "none", anim[] = "MOVE_RUN : IDLE_KNL", ghost[] = "ghost";
    const COldCinemaElement move(cue, {}, nullptr, anim, ghost, 3, 0.5f, COldCinemaElement::BLOCK_BEGIN, true, CRC("m"),
            false, 1.0f, 2.0f);
    CHECK(!move._CueName[0] && !std::strcmp(move._GhostName, "ghost") && move._Move == CINEMA_MOVE_RUN);
    CHECK(!std::strcmp(move._MoveEndPosture, "IDLE_KNL") && move._TimeIndex == 3 && move._fShakeTime == 2.0f);
    char still[] = "IDLE_STD_SIGHT", spoken[] = "hello";
    const COldCinemaElement idle(spoken, {}, nullptr, still, nullptr, 0, 0.0f, COldCinemaElement::BLOCK_IN, false,
            CRC(), false, 0.0f, 0.0f);
    CHECK(!std::strcmp(idle._CueName, "hello") && idle._Idle == CINEMA_IDLE_STD_SIGHT && idle._Move == CINEMA_MOVE_NONE);
}

// The manager's lists without data: names, ids, kills, references to sets of animations
static void TestManager() {
    CCinematicManager &manager = CCinematicManager::Get();
    auto *first = new CIncidentalCinematic(Setup(CRC("first")));
    auto *second = new CIncidentalCinematic(Setup(CRC("second")));
    CHECK(first->_uniqueID != second->_uniqueID);
    manager._NowPlayingCinematics.Append(first);
    manager._QueuedCinematics.Append(second);
    ZeroList<CCinematic *> *list = nullptr;
    CHECK(manager.FindPlayingOrQueuedCinematic(CRC("second"), &list) == second && list == &manager._QueuedCinematics);
    CHECK(manager.FindPlayingOrQueuedCinematic(first->_uniqueID, &list) == first);
    CHECK(list == &manager._NowPlayingCinematics && manager.FindPlayingCinematic(second->_uniqueID) == nullptr);
    CHECK(manager.PlayingOrQueuedCinematicExists(CRC("first")) && !manager.IsDone(first->_uniqueID));
    CHECK(!manager.AreAnyCinematicsPlayingWithName(CRC("first")) && manager.IsDone(12345));

    CEventAnimSet *set = new CEventAnimSet;
    set->Setup(CRC("set"));
    manager._LoadingCinematics.Append(set);
    {
        const CEventAnimSetPtr pointer = CEventAnimSet::Create(CRC("set"));
        CHECK(pointer.Get() == set && set->_RefCount == 1 && int(pointer) == 1);
        CEventAnimSetPtr other;
        CHECK(other != pointer && !int(other));
        other = pointer;
        CHECK(other == pointer && set->_RefCount == 2);
        std::vector<unsigned char> memory(0x100);
        CBitStream stream(memory.data(), static_cast<uint32_t>(memory.size()), false);
        CEventAnimSet::Save(&stream, other);
        CEventAnimSet::Save(&stream, CEventAnimSetPtr());
        stream.SeekBit(0);
        CEventAnimSetPtr loaded, nobody;
        CEventAnimSet::Load(&stream, loaded);
        CEventAnimSet::Load(&stream, nobody);
        CHECK(loaded == pointer && set->_RefCount == 3 && !int(nobody));
        other = nullptr;
        CHECK(set->_RefCount == 2);
    }
    CHECK(set->_RefCount == 0);
    set->Update(0.033f);
    CHECK(set->_bIsDone);

    first->Kill();
    CHECK(first->_bKilled);
    manager.Cleanup();
    CHECK(manager.IsDone(second->_uniqueID) && !CEventAnimSet::_EventAnimSetList.GetCount());
}

static void TestDialog() {
    COngoingDialog::SetMaxID(0);
    COngoingDialog dialog(CRC("alpha"), 2.0f, 5.0f);
    CHECK(dialog.GetID() == 0 && COngoingDialog::GetMaxID() == 1 && dialog.IsEmpty());
    auto *event = new CDialogEvent(Setup(CRC("talk")));
    CHECK(event->_Delay == -1.0f && event->GetDialogEvent() == event);
    event->Setup(CRC(0x83d46032), 1.5f, 7.0f);
    CHECK(event->_State == CAIOrator::TVO_COMBAT && event->GetDelay(5.0f) == 7.0f && event->GetDelay(9.0f) == 9.0f);
    CHECK(event->InState(1.0f) && event->InRange(false));  // nobody is asked for: nobody is missing
    CHECK(!event->InRange(true));                          // but nobody listens
    dialog.AddEvent(event);
    dialog.SetPlayingCinematic(-1);
    dialog.Update(0.25f);
    dialog.Update(0.25f);
    CHECK(dialog._fTimeSinceLastPlay == 0.5f);

    std::vector<unsigned char> memory(0x1000);
    CBitStream stream(memory.data(), static_cast<uint32_t>(memory.size()), false);
    dialog.LoadSave(&stream, LSP_TYPE_SAVE);
    const uint32_t length = stream.TellBit();
    stream.SeekBit(0);
    COngoingDialog other(CRC("alpha"), 2.0f, 5.0f);
    other.LoadSave(&stream, LSP_TYPE_LOAD);
    CHECK(stream.TellBit() == length && other.GetID() == 0 && other._fTimeSinceLastPlay == 0.5f);
    CHECK(other._Dialog.GetCount() == 1 && other._Dialog.GetFirst()->info->_Name == CRC("talk"));
}

// Whether a line can be said is asked for every line in every step. The quick answer against the two it stands for, with a fire
// team of three, four men of no team and somebody who isn't there; men who are down, too far away or busy with something else
static void TestCanBeSaid() {
    struct StandingSoldier : CSoldier {
        void Update(float) override {}
    };
    CAIManager &manager = CAIManager::Get();
    auto *faction = new CFaction;
    faction->_crcFactionName = CFactionManager::Get()._crcSinglePlayerFaction;
    faction->_alphaGroup = CRC("the first group");
    CFactionManager::Get()._factionList.Append(faction);
    auto *group = new CGroup(faction->_alphaGroup, true);
    CGroupManager::Get()._groupList.Append(group);
    const CAITeamHandle team = manager._teamHandleManager.GetNewAITeam(CRC("the first team"));

    static const char *const names[] = {"one", "two", "three", "four", "five", "six", "seven", "nobody", "ALPHA", "*Root"};
    CCore *cores[7];
    for (int i = 0; i < 7; i++) {
        auto *actor = new (std::calloc(1, sizeof(CAISoldier))) CAISoldier;
        cores[i] = new (std::calloc(1, sizeof(CSoldierCore))) CSoldierCore;
        cores[i]->_pActor = actor;
        actor->_pCore = cores[i];
        actor->_pSoldier = new StandingSoldier;
        actor->_Label = CRC(names[i]);
        if (i < 3) {
            actor->_TeamHandle = team;
            team->_Soldiers.Append(cores[i]);
            group->_memberList.Append(cores[i]);
        }
        manager._MiscActors.Append(cores[i]);
    }
    CIncidentalCinematicSetup *setup = Setup(CRC("asked"));
    setup->_pRoot = cores[0];
    CDialogEvent event(setup);
    CHECK(event.FindTeam(CRC("ALPHA"), true) == team.GetAITeam());
    CHECK(event.FindCore(Param("six"), true) == cores[5] && !event.FindCore(Param("nobody"), true));
    CHECK(manager.FindHumanTarget(CRC("six"), 6) == cores[5] && !manager.FindHumanTarget(CRC("six"), 5));

    std::mt19937 dice(1);
    const auto Of = [&](unsigned n) { return static_cast<int>(dice() % n); };
    int can = 0;
    for (int round = 0; round < 50000; round++) {
        event._ActorList.RemoveAll();
        event._UnrequiredActorList.RemoveAll();
        for (int n = Of(4); n > 0; n--) {
            const CCinemaCRCParam actor = Param(names[Of(std::size(names))]);
            event._ActorList.Append(actor);
            if (!Of(3))
                event.AddUnrequired(event._ActorList.GetFirst()->info);
        }
        event._State = Of(4) ? CAIOrator::TVO_IDLE : CAIOrator::TVO_COMBAT;
        event._fStateTime = static_cast<float>(Of(2)) - 1.0f;
        for (CCore *core : cores) {
            CAISoldier &man = *core->GetAISoldier();
            man._pSoldier->_CurPos = ZeroVector3(static_cast<float>(Of(13)), 0.0f, 0.0f);  // more than ten metres is too far
            man._pSoldier->_DmgState = Of(16) ? DMG_NONE : DMG_DEAD;
            man._Orator._VOState = Of(8) ? CAIOrator::TVO_IDLE : CAIOrator::TVO_COMBAT;
            man._Orator._TimeInVOState = Of(12) ? 1.0f : 0.5f;
        }
        CCore *viewed = Of(20) ? cores[Of(std::size(cores))] : nullptr;
        CHUDCmd::Get()._pViewedCore = viewed;
        const float fMinTime = Of(4) ? 0.25f : 1.0f;
        const bool both = event.InRange(true) && event.InState(fMinTime);
        CHECK(event.CanBeSaid(viewed, fMinTime) == both);
        can += both;
    }
    CHECK(can > 10000 && can < 40000);

    CHUDCmd::Get()._pViewedCore = nullptr;
    manager._MiscActors.RemoveAll();
    manager._teamHandleManager.Cleanup();
    CGroupManager::Get()._groupList.RemoveAll();
    CFactionManager::Get()._factionList.RemoveAll();
}

static void TestPositions() {
    CVehicleEnterExitCinematic cinematic;
    CHECK(cinematic._Name == CRC("EVENT_VehicleEnterExitCinematic") && !cinematic._bEnter);
    CRC nodes[4];
    CVehicleEnterExitCinematic::GetNodes(CRC(0x30d14768), true, nodes, false);
    for (const CRC node : nodes) {
        cinematic.Setup(node);
        CHECK(cinematic._Name == CRC("EVENT_HumveeEnter") && cinematic._bEnter);
    }
    CVehicleEnterExitCinematic::GetNodes(CRC(0x30d14768), true, nodes, true);
    CHECK(nodes[0] == CRC("LB_ENTER_GUN"));
    CVehicleEnterExitCinematic::GetNodes(CRC(0x80ad950e), false, nodes, false);
    for (const CRC node : nodes) {
        cinematic.Setup(node);
        CHECK(cinematic._Name == CRC("EVENT_M923BackExit") && !cinematic._bEnter);
    }
}

static std::string Bits(float value) {
    uint32_t bits;
    std::memcpy(&bits, &value, 4);
    char text[12];
    std::snprintf(text, sizeof text, "%08x", bits);
    return text;
}

static std::string Name(CRC crc) {
    char text[12];
    std::snprintf(text, sizeof text, "%08x", crc.crc);
    return text;
}

static std::string Text(const CCinemaCRCParam &param) {
    return Name(param._cParam) + "/" + Name(param._cChildObject) + "/" + Bits(param._fNum) + "/"
            + std::to_string(param._bIsWildcard + 2 * param._bDialogOnly);
}

static void Write(std::ostream &out, const CCinemaElement *element, int depth, int &count) {
    const CCinemaElementSetup &setup = *element->_pSetup;
    count++;
    out << std::string(static_cast<size_t>(depth), ' ') << Name(setup._cName) << ' ' << setup._ParentType << ' '
        << setup._DataType << ' ' << Bits(setup._fDelay) << ' ' << Bits(setup._fProximity) << ' ' << Text(setup._Actor)
        << ' ' << Text(setup._Action) << ' ' << Text(setup._ExtraParam1) << ' ' << Text(setup._ExtraParam2) << ' '
        << setup._Condition << ' ' << (setup._sCue ? setup._sCue : "-") << " skip " << element->_bSkipOnFail << " parents";
    for (auto *node = setup._cParentNames.GetFirst(); node; node = node->next)
        out << ' ' << Name(node->info._cElement) << (node->info._bSkipOnFail ? "&" : "");
    out << " extra";
    for (auto *node = element->_ExtraParentList.GetFirst(); node; node = node->next)
        out << ' ' << Name(node->info._pElement->_pSetup->_cName) << (node->info._bSkipOnFail ? "&" : "");
    out << " /";
    for (auto *node = element->_ExtraChildrenList.GetFirst(); node; node = node->next)
        out << ' ' << Name(node->info->_pSetup->_cName);
    out << '\n';
    for (auto *node = element->_ChildrenList.GetFirst(); node; node = node->next)
        Write(out, node->info, depth + 1, count);
}

// What a cinematic's Load makes of its spreadsheet. Returns the count of elements.
static int Write(std::ostream &out, const CIncidentalCinematic &cinematic) {
    int count = 0;
    out << "cinematic " << Name(cinematic._Name) << '\n';
    for (auto *node = cinematic._TimeLine._TimeLine.GetFirst(); node; node = node->next)
        Write(out, node->info, 1, count);
    for (auto *node = cinematic._ActorList.GetFirst(); node; node = node->next)
        out << " actor " << Text(node->info) << '\n';
    return count;
}

static bool OpenFile(const std::string &name) {
    std::snprintf(CCampaignManager::_pakName, sizeof CCampaignManager::_pakName, "%s", name.c_str());
    CCinematicManager &manager = CCinematicManager::Get();
    manager.Cleanup();
    manager.CacheCinFiles(false);
    return manager._ChapterTOC.GetCount() > 0;
}

static std::vector<std::string> Files() {
    std::vector<std::string> names;
    for (const auto &path : test::InstalledLevels(files::DataFolder()))  // they are called like the levels
        if (files::Exists(("Cinematics\\" + path.stem().string() + ".cin").c_str()))
            names.push_back(path.stem().string());
    if (files::Exists("Cinematics\\common.cin"))
        names.push_back("common");
    return names;
}

static bool Install() {
    const char *install = std::getenv("FSW_TEST_TH_INSTALL");
    if (!install)
        return false;
    files::SetDataFolder(install);
    SetUnportedQuiet(true);
    return true;
}

static int Dump(const char *name, const char *path) {
    if (!Install() || !OpenFile(name))
        return 1;
    CCinematicManager &manager = CCinematicManager::Get();
    std::ofstream out(path);
    for (int i = 0; i < manager._ChapterTOC.GetCount(); i++) {
        CIncidentalCinematic cinematic(Setup(manager._ChapterTOC.GetData()[i].name, true));
        CHECK(manager.LoadCinematicData(&cinematic, true));
        cinematic._pCinData->Finish();
        cinematic.Load();
        Write(out, cinematic);
    }
    return failures != 0;
}

static int TestData() {
    if (!Install()) {
        std::cout << "skipped: FSW_TEST_TH_INSTALL is not set\n";
        return 77;
    }
    std::map<int, int> types;
    int cinematics = 0, elements = 0, anims = 0, conditions = 0, lost = 0, empty = 0, talking = 0;
    const std::vector<std::string> names = Files();
    CHECK(names.size() == std::size(test::kLevels) + 1);
    CCinematicManager &manager = CCinematicManager::Get();
    for (const std::string &name : names) {
        CHECK(OpenFile(name));
        // Known before a scene is loaded, for all machines of a session
        const std::vector<std::pair<CRC, int>> all = manager.GetMouths();
        const std::map<unsigned int, int> mouths = [&] {
            std::map<unsigned int, int> map;
            for (const auto &[line, frames] : all)
                map.emplace(line.crc, frames);
            return map;
        }();
        for (int i = 0; i < manager._ChapterTOC.GetCount(); i++) {
            const CRC crc = manager._ChapterTOC.GetData()[i].name;
            CIncidentalCinematic cinematic(Setup(crc, true));
            CHECK(manager.LoadCinematicData(&cinematic, true));
            CCinematicData &data = *cinematic._pCinData;
            CHECK(CCinematicData::Find(crc) == &data);
            data.Finish();
            CHECK(data._bDone && data._VOTable && data._CSV);
            for (const VOLine &line : data._VOTable->_Lines) {
                const auto it = mouths.find(line.key.crc);
                // A scene of Bus Depot's versus map has three lines with a mouth that stands still, and another scene has them moving.
                const int frames = CountLipFrames(line.lipData);
                CHECK((it != mouths.end() ? it->second : -1) == frames || (!frames && crc.crc == 0xcc551c4e));
                talking += it != mouths.end();
            }
            const int before = g_NodeCounter;
            cinematic.Load();
            std::ostringstream text;
            const int count = Write(text, cinematic);
            CHECK(g_NodeCounter - before == count);  // nothing is alive outside of the tree
            cinematics++;
            elements += count;
            empty += !count;
            anims += data._SoldierAnims._AnimCount + data._CivilianAnims._AnimCount;
            int rows = 0;
            std::string copy = data._CSV;
            CCSVParser parser;
            char *buffer = new char[copy.size() + 1];
            std::memcpy(buffer, copy.c_str(), copy.size() + 1);
            parser.InitFromBuffer(buffer);
            for (; !parser.IsEmptyRow(rows); rows++) {
                const TCinDataType type = cinematic.GetDataType(CRC(parser.GetAt(rows, 1)));
                types[type]++;
                const int condition = std::atoi(parser.GetAt(rows, 11));
                conditions += condition != 0;
                if (type == ONGOING_DIALOG || type == UNREQUIRED)
                    lost--;
            }
            lost += rows - count;

            // Another one of the same name shares the data; the last one takes it along
            {
                CIncidentalCinematic again(Setup(crc, true));
                CHECK(manager.LoadCinematicData(&again, true) && again._pCinData == &data && data.GetRefCount() == 2);
            }
            CHECK(data.GetRefCount() == 1);
        }
        CHECK(!CCinematicData::s_CinematicData.GetCount() && !g_NodeCounter);
    }
    manager.Cleanup();
    CHECK(cinematics == 1743 && elements == 5802 && lost == 12);  // 5 without their parent, 7 that are their own
    std::cout << names.size() << " files, " << talking << " lines with a mouth, " << cinematics << " cinematics (" << empty << " without elements), " << elements
              << " elements, " << lost << " lost rows, " << anims << " animations, " << conditions << " conditions, types";
    for (const auto &[type, count] : types)
        std::cout << ' ' << type << ':' << count;
    std::cout << '\n';
    return failures != 0;
}

// The buttons beside the battle drills' films
static void TestFilmPrompts() {
    using namespace film_prompts;
    CHECK(FindDrill("d:\\Video\\BattleDrill_07.bik") == 7 && FindDrill("battledrill_19") == 19);
    CHECK(!FindDrill("battledrill_20") && !FindDrill("battledrill_") && !FindDrill("SR_1.bik"));
    const auto kAll = Get(1, 29.0f);
    CHECK(kAll.size() == 4);
    if (kAll.size() == 4) {
        CHECK(kAll[0].button == u'X' && !kAll[0].held && kAll[0].alpha == 1.0f && kAll[0].places == 4);
        CHECK(kAll[1].button == u'<' && kAll[1].direction == '*' && !kAll[1].held);
        CHECK(kAll[2].button == u'A' && kAll[2].held && kAll[2].place == 2);
        CHECK(kAll[3].button == u'<' && kAll[3].direction == 'd');
    }
    CHECK(Get(1, 3.3f).size() == 2 && Get(1, 3.0f).size() == 2 && Get(1, 2.9f).size() == 1);  // the second one comes
    CHECK(Get(1, 15.0f).empty() && GetAlpha(1, 15.0f) == 0.0f && GetAlpha(1, 5.0f) == 1.0f && Get(4, 10.0f).empty());
    CHECK(GetAlpha(1, 2.4f) == 1.0f && Get(1, 2.4f).empty() && GetAlpha(1, 11.6f) == 1.0f && GetAlpha(1, 2.0f) == 0.0f);  // the plate is there before and after
    CHECK(GetKey(2, 8.0f) && !GetKey(1, 5.0f) && !GetKey(2, 15.0f));
    // Never two groups at once, none without a picture
    for (int drill = 1; drill <= 19; drill++) {
        int shown = 0;
        for (int t = 0; t < 1450; t++) {
            for (const Prompt &kPrompt : Get(drill, float(t) / 10.0f)) {
                shown++;
                CHECK(std::u16string_view(u"ABXY<l01R2468").find(kPrompt.button) != std::u16string_view::npos);
                CHECK((kPrompt.button == u'<') == (kPrompt.direction != 0) && kPrompt.places <= 4);
            }
        }
        CHECK((shown > 0) == (drill != 4));
    }
    // The PS2's second pair of the last drill comes a second earlier; no other drill differs
    CHECK(Get(19, 35.5f, true).size() == 1 && Get(19, 35.5f).empty() && GetAlpha(19, 34.9f, true) == 1.0f && GetAlpha(19, 41.9f, true) == 0.0f);
    CHECK(Get(18, 22.0f, true).size() == Get(18, 22.0f).size());
}

int main(int argc, char **argv) {
    CSoundEngineXACT::Get();  // the files hold sound banks
    if (argc > 1 && !std::strcmp(argv[1], "--data"))
        return TestData();
    if (argc > 3 && !std::strcmp(argv[1], "--dump"))
        return Dump(argv[2], argv[3]);
    SetUnportedQuiet(true);
    TestParsing();
    TestOldElement();
    TestManager();
    TestDialog();
    TestCanBeSaid();
    TestPositions();
    TestFilmPrompts();
    if (!failures)
        std::cout << "ok\n";
    return failures != 0;
}
