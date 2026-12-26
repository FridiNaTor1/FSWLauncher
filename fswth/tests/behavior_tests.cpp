// The behaviours and triggers. --data: every record of every level of FSW_TEST_TH_INSTALL is parsed; --records RECORDS.bin OUT.txt:
// writes the records and what the parser makes of them, --triggers LEVEL OUT.txt: the triggers of a level before the mission's first
// step, both as tools/th/scripts.py writes the original's.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <vector>
#if __has_include(<cxxabi.h>)
#include <cxxabi.h>
#endif

#include "fswth/import/wld.h"
#include "fswth/import/world.h"
#include "fswth/main/CApplicationManager.h"
#include "fswth/main/InitHandler.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/sound_output.h"
#include "fswth/runtime/unported_list.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/sound/CSoundEngineXACT.h"
#include "fswth/tests/script_members.inc"
#include "fswth/utility/CBitStream.h"
#include "fswth/tests/installed.h"

using namespace fswth;

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::cerr << __FILE__ << ":" << __LINE__ << ": " #x "\n"; \
            failures++; \
        } \
    } while (0)

static std::string Hex(uint32_t value) {
    char text[12];
    std::snprintf(text, sizeof text, "%08x", value);
    return text;
}

template <typename T>
static std::string Text(const T &value) {
    static_assert(std::is_integral_v<T> || std::is_enum_v<T>);
    return std::to_string(static_cast<long long>(value));
}

static std::string Text(float value) {
    uint32_t bits;
    std::memcpy(&bits, &value, 4);
    return Hex(bits);
}

static std::string Text(CRC value) {
    return Hex(static_cast<uint32_t>(value.crc));
}

static std::string Text(const ZeroVector3 &value) {
    return Text(value.x) + "/" + Text(value.y) + "/" + Text(value.z);
}

template <size_t N>
static std::string Text(const CRC (&value)[N]) {
    std::string text;
    for (const CRC crc : value)
        text += (text.empty() ? "" : "/") + Text(crc);
    return text;
}

template <size_t N>
static std::string Text(const char (&value)[N]) {
    return '"' + std::string(value, strnlen(value, N)) + '"';
}

template <int N>
static std::string Text(const ZeroStrT<N> &value) {
    return '"' + std::string(value.GetString()) + '"';
}

template <typename T>
static std::string Text(const ZeroList<T> &list) {
    std::string text = "[";
    for (auto *node = list.GetFirst(); node; node = node->next) {
        if constexpr (std::is_same_v<T,char>)
            text += node->info;
        else
            text += (text.size() > 1 ? " " : "") + Text(node->info);
    }
    return text + "]";
}

#define B(base) Members(out, static_cast<const base *>(p));
#define M(member) out << " " #member "=" << Text(p->member);
#define CLASS(name, members) \
    static void Members([[maybe_unused]] std::ostream &out, [[maybe_unused]] const name *p) { members }
#include "fswth/tests/script_members.inc"
#undef CLASS
#undef M
#undef B

struct Writer {
    const char *name;
    const std::type_info &type;
    void (*write)(std::ostream &, const CScript *);
};
static const std::vector<Writer> kWriters = {
#define CLASS(name, members) \
    {#name, typeid(name), [](std::ostream &out, const CScript *p) { Members(out, static_cast<const name *>(p)); }},
#include "fswth/tests/script_members.inc"
#undef CLASS
};

// What a script writes into a saved game in one pass: the count of bits and their bytes
static std::string Save(CLoadSave *script, TLoadSavePass pass) {
    std::vector<unsigned char> memory(0x2000);
    CBitStream stream(memory.data(), static_cast<uint32_t>(memory.size()), false);
    script->LoadSave(&stream, pass);
    std::string text = std::to_string(stream.TellBit()) + ":";
    for (uint32_t i = 0; i < (stream.TellBit() + 7) / 8; i++) {
        char byte[4];
        std::snprintf(byte, sizeof byte, "%02x", memory[i]);
        text += byte;
    }
    return text;
}

// The records of all levels, without the ones that are the same; none is active, so nothing but the parser runs.
static std::vector<std::string> Records(const std::filesystem::path &install) {
    std::set<std::string> known;
    std::vector<std::string> records;
    int all = 0;
    for (const auto &path : test::InstalledLevels(install, true)) {
        const std::vector<uint8_t> file = test::ReadInstalledFile(path);
        import::WldPak pak;
        std::string error;
        if (!pak.load(file, &error)) {
            std::cerr << path.filename() << ": " << error << "\n";
            failures++;
            continue;
        }
        for (const auto &temp : pak.tempFiles()) {
            import::World world;
            if (temp.data.size() <= 4 || temp.data[0] != import::World::kVersion || !world.read(temp.data))
                continue;
            for (const import::WorldChunk &chunk : world.chunks) {
                if (chunk.tag != import::WorldTag("BEHV"))
                    continue;
                std::string text(reinterpret_cast<const char *>(chunk.data.data()), chunk.data.size());
                const size_t name = text.find('\0') + 1, active = text.find('\0', name) + 1, end = text.find('\0', active);
                CHECK(name && active && end != std::string::npos && end > active);
                text.replace(active, end - active, "bool active 0");
                all++;
                if (known.insert(text).second)
                    records.push_back(std::move(text));
            }
        }
    }
    std::cout << std::size(test::kLevels) + 1 << " levels, " << all << " records, " << records.size() << " different\n";
    return records;
}

static int Data(const char *recordsPath, const char *outPath) {
    const char *install = std::getenv("FSW_TEST_TH_INSTALL");
    if (!install) {
        std::cout << "skipped: FSW_TEST_TH_INSTALL is not set\n";
        return 77;
    }
    SetUnportedQuiet(true);
    CSettings::Init();  // a behaviour reads the name of the level
    CSoundEngineXACT::Get();
    std::map<std::string, int> kinds;
    std::ofstream binary, out;
    if (recordsPath) {
        binary.open(recordsPath, std::ios::binary);
        out.open(outPath);
    }
    int count = 0;
    for (const std::string &record : Records(install)) {
        if (count++ % 1000 == 0)
            ScriptID::Setup();
        const std::string line = record.c_str(), name = line.substr(1, line.size() - 1 - std::strlen("Descriptor]"));
        std::vector<char> buffer(record.begin(), record.end());
        buffer.resize(buffer.size() + 2);
        const size_t unported = GetUnportedCalls().size();
        CScript *script = CBehaviorFactory::CreateScript(buffer.data(), static_cast<int>(record.size()));
        CHECK((script != nullptr) == (name != "Cnone"));  // a few records say so
        std::ostringstream text;
        const auto writer = std::find_if(kWriters.begin(), kWriters.end(),
                [script](const auto &w) { return script && w.type == typeid(*script); });
        text << (writer != kWriters.end() ? writer->name : name);  // the record's name can be another than the class's
        if (writer != kWriters.end())
            writer->write(text, script);
        if (script)
            for (const TLoadSavePass pass : {LSP_TYPE_SAVE, LSP_LINK_SAVE, LSP_SAVE})
                text << " " << Save(script, pass);
        else
            text << " none", failures += script != nullptr;
        kinds[name]++;
        for (size_t i = unported; i < GetUnportedCalls().size(); i++)
            std::cerr << name << " calls " << GetUnportedCalls()[i] << "\n";
        const auto size = static_cast<uint32_t>(record.size());
        binary.write(reinterpret_cast<const char *>(&size), 4) << record;
        out << text.str() << "\n";
    }
    std::cout << kinds.size() << " kinds\n";
    CHECK(count > 0);
    return failures != 0;
}

// "fswth::CTimerTrigger" of a type of ours
static std::string ClassName(const std::type_info &type) {
#if __has_include(<cxxabi.h>)
    int status = 0;
    char *name = abi::__cxa_demangle(type.name(), nullptr, nullptr, &status);
    const std::string text = name ? name : type.name();
    std::free(name);
#else
    const std::string text = type.name();
#endif
    const size_t at = text.rfind("::");
    return at == std::string::npos ? text : text.substr(at + 2);
}

// Kind, what it saves (of links to others only the size) and its operands
static std::string Text(CExpression *trigger) {
    if (!trigger)
        return "null";
    const std::string links = Save(trigger, LSP_LINK_SAVE);
    const std::string text = ClassName(typeid(*trigger)) + " " + Save(trigger, LSP_TYPE_SAVE) + " "
            + links.substr(0, links.find(':')) + " " + Save(trigger, LSP_SAVE);
    if (auto *both = dynamic_cast<CExpAnd *>(trigger))
        return text + " ( " + Text(both->_pLeft) + " , " + Text(both->_pRight) + " )";
    if (auto *any = dynamic_cast<CExpOr *>(trigger))
        return text + " ( " + Text(any->_pLeft) + " , " + Text(any->_pRight) + " )";
    if (auto *no = dynamic_cast<CExpNot *>(trigger))
        return text + " ( " + Text(no->_pArg) + " )";
    return text;
}

static int WriteTriggers(const char *outPath) {
    std::ofstream out(outPath);
    int count = 0;
    for (auto *node = CScriptManager::Get()._ScriptTriggerList.GetFirst(); node; node = node->next, count++) {
        out << Text(node->info->_cName);
        CTrigger made;
        if (!node->info->_pTrigger) {  // nobody has asked for it yet
            made = CScriptManager::Get().CreateTrigger(node->info->_cName);
            out << (node->info->_pTrigger ? " new" : "");
        }
        if (node->info->_pTrigger)
            out << " " << Text(node->info->_pTrigger);
        else
            out << " none";
        out << "\n";
    }
    out.close();
    return count;
}

class CBeforeFirstStep : public CTimerTrigger {
public:
    CBeforeFirstStep(const char *outPath, int &count) : CTimerTrigger(0.0f, false, true, false), outPath(outPath), count(count) {}
    bool Update(float) override {
        if (count < 0)
            count = WriteTriggers(outPath);
        return false;
    }
    const char *outPath;
    int &count;
};

static int Triggers(const char *level, const char *outPath) {
    const char *install = std::getenv("FSW_TEST_TH_INSTALL");
    if (!install)
        return 77;
    const std::filesystem::path user = std::filesystem::temp_directory_path() / ("th_triggers_" + std::string(level));
    std::filesystem::create_directories(user);
    files::SetDataFolder(install);
    files::SetUserFolder(user);
    SetUnportedQuiet(true);
    display::Options picture;
    picture.hidden = true;
    frame::Options options;
    options.hidden = true;
    options.step = 33;
    CHECK(display::Init(picture) && frame::Init(options));
    sound_output::Options sound;
    sound.device = false;
    sound_output::Init(sound);
    ApplicationInit();
    CSettings::Get().SetCommandLineLevel((std::string(level) + ".pak").c_str());
    CSettings::Get().LoadShell();
    CApplicationManager &manager = CApplicationManager::Get();
    manager.Init();
    manager.ContextSwitch("Shell");
    int count = -1;
    while (count < 0 && frame::Count() < 3000) {
        // Loading ends and the first step runs in one frame: the first trigger that is updated writes the others down.
        if (!CScriptManager::Get()._kTriggerExpressionsArray.GetCount())
            (new CBeforeFirstStep(outPath, count))->AddActiveRef();
        frame::Begin();
        manager.Run();
    }
    std::cout << level << ": " << count << " triggers\n";
    std::error_code ignored;
    std::filesystem::remove_all(user, ignored);
    std::fflush(nullptr);
    std::_Exit(count <= 0);
}

// Every kind of trigger is looked at in each step; the logical expressions and the manual trigger are not.
static void TestTriggersAreUpdated() {
    CScriptManager &manager = CScriptManager::Get();
    const CRC notUpdated[] = {"CExpAnd", "CExpOr", "CExpNot", "CManualTrigger"};
    uint32_t noName[4] = {};  // the manual trigger reads its name
    int kinds = 0, listed = 0;
    for (auto *node = manager._kExpressionCreators.Minimum(); node; node = node->Next(), kinds++) {
        const int before = manager._kTriggerExpressionsArray.GetCount();
        CBitStream stream(noName, sizeof noName, false);
        CExpression *pExp = node->info(&stream);
        const bool bListed = manager._kTriggerExpressionsArray.GetCount() == before + 1;
        listed += bListed;
        if (bListed == (std::ranges::find(notUpdated, node->key) != std::end(notUpdated))) {
            std::cerr << pExp->GetDebugName() << " " << Hex(node->key.crc) << (bListed ? " is" : " is not") << " updated\n";
            failures++;
        }
    }
    CHECK(kinds > 60);
    CHECK(listed > 60);

    CTrigger timer = CTimerTrigger::CreateTrigger(0.099f, false, true, false);
    timer._pExp->AddActiveRef();
    for (int step = 1; step <= 5; step++) {
        manager.Update(0.033f);
        CHECK(timer.Evaluate() == (step > 3));  // looks at the time before the step
    }
    timer._pExp->RemActiveRef();
}

int main(int argc, char **argv) {
    if (argc == 4 && !std::strcmp(argv[1], "--records"))
        return Data(argv[2], argv[3]);
    if (argc == 4 && !std::strcmp(argv[1], "--triggers"))
        return Triggers(argv[2], argv[3]);
    if (argc == 2 && !std::strcmp(argv[1], "--data"))
        return Data(nullptr, nullptr);
    TestTriggersAreUpdated();
    std::cout << "th_behavior_tests " << (failures ? "FAILED" : "ok") << "\n";
    return failures != 0;
}
