// A program's settings file, read at its start and written again (platform/settings_ini.h, ini::save): one that isn't there,
// one that is there and can't be read now, and one that is damaged.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <random>
#include <string>
#include <utility>

#include "platform/settings_ini.h"
#include "unread_file.h"

using namespace fsw;
using namespace fsw::tests;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x), ++failures; \
    } while (0)

static fs::path g_File;

static void Put(const std::string& text) { std::ofstream(g_File, std::ios::binary) << text; }
static std::string Get() {
    std::ifstream in(g_File, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
static void ExpectFile(int line, const std::string& wanted) {
    if (const std::string is = Get(); is != wanted)
        std::printf("line %d, the file:\n%s\nexpected:\n%s\n", line, is.c_str(), wanted.c_str()), ++failures;
}

struct Program {
    int volume = 80;
    std::string name = "nobody";
    bool fog = true;
    ini::Unread unread;

    Program() {
        std::string text;
        const FileRead read = readWholeFile(g_File, text);
        const ini::Document doc = ini::parse(text);
        if (const std::string* v = doc.find("sound", "volume")) volume = std::atoi(v->c_str());
        if (const std::string* v = doc.find("player", "name")) name = *v;
        if (const std::string* v = doc.find("picture", "fog")) fog = *v == "1";
        if (read == FileRead::Failed) Fill(unread.emplace());
    }
    void Fill(ini::Document& doc) const {
        doc.set("sound", "volume", std::to_string(volume));
        doc.set("player", "name", name);
        doc.set("picture", "fog", fog ? "1" : "0");
    }
    bool Save() {
        return ini::save(g_File, unread, [&](ini::Document& doc) { Fill(doc); }, "Settings.\n0 or 1");
    }
};

static const std::string HEADER = "; Settings.\n; 0 or 1\n";
static const std::string PLAYERS = "; mine\n[player]\nname = Joe\n[own]\nkept = a b\n[sound]\nvolume = 20\n";

static void TestMissing() {
    fs::remove(g_File);
    Program program;
    CHECK(!program.unread && program.Save());
    ExpectFile(__LINE__, HEADER + "\n[sound]\nvolume = 80\n\n[player]\nname = nobody\n\n[picture]\nfog = 1\n");
}

static void TestWhole() {
    Put(PLAYERS);
    Program program;
    CHECK(!program.unread && program.volume == 20 && program.name == "Joe" && program.fog);
    program.fog = false;
    CHECK(program.Save());
    ExpectFile(__LINE__, HEADER + "\n[player]\nname = Joe\n\n[own]\nkept = a b\n\n[sound]\nvolume = 20\n\n[picture]\nfog = 0\n");
}

// What a cut or scribbled file still says counts, the rest gets the standard values
static void TestDamaged() {
    Put(PLAYERS.substr(0, PLAYERS.find("volume")) + std::string("vol\0\xff\n[", 7));
    Program program;
    CHECK(!program.unread && program.volume == 80 && program.name == "Joe");
    CHECK(program.Save());
    ExpectFile(__LINE__, HEADER + "\n[player]\nname = Joe\n\n[own]\nkept = a b\n\n[sound]\nvolume = 80\n\n[picture]\nfog = 1\n");
}

static void TestUnwritable() {
    const fs::path file = std::exchange(g_File, g_File / "below.ini");
    Program program;
    CHECK(!program.Save());
    g_File = file;
}

#ifndef _WIN32
static void TestUnread(Unread how) {
    const auto rest = [](const char* volume, const char* fog) {
        return HEADER + "\n[player]\nname = Joe\n\n[own]\nkept = a b\n\n[sound]\nvolume = " + volume + "\n\n[picture]\nfog = " + fog + "\n";
    };
    Put(PLAYERS);
    auto unread = std::make_optional<UnreadFile>(g_File, how);
    Program program;
    CHECK(program.unread && program.volume == 80 && program.name == "nobody");
    CHECK(!program.Save() && unread->IsUntouched());
    program.fog = false;
    CHECK(!program.Save() && unread->IsUntouched());
    unread.reset();  // it can be read again: only what the player has changed goes in
    ExpectFile(__LINE__, PLAYERS);
    CHECK(program.Save());
    ExpectFile(__LINE__, rest("20", "0"));
    const auto earlier = fs::last_write_time(g_File) - std::chrono::hours(1);
    fs::last_write_time(g_File, earlier);
    CHECK(program.Save() && fs::last_write_time(g_File) == earlier);  // (nothing new)
    program.volume = 30;
    unread.emplace(g_File, how);
    CHECK(!program.Save() && unread->IsUntouched());
    unread.reset();
    CHECK(program.Save());
    ExpectFile(__LINE__, rest("30", "0"));
    program.volume = 80, program.fog = true;  // back to what the program started with: the player's choice as well
    CHECK(program.Save());
    ExpectFile(__LINE__, rest("80", "1"));

    // never changed
    Put(PLAYERS);
    unread.emplace(g_File, how);
    Program other;
    unread.reset();
    CHECK(other.Save());
    ExpectFile(__LINE__, PLAYERS);
    // gone in the meantime: a new one, and from then on as always
    fs::remove(g_File);
    CHECK(other.Save() && !other.unread);
    ExpectFile(__LINE__, HEADER + "\n[sound]\nvolume = 80\n\n[player]\nname = nobody\n\n[picture]\nfog = 1\n");

    // only later
    Put(PLAYERS);
    Program third;
    third.fog = false;
    unread.emplace(g_File, how);
    CHECK(!third.unread && !third.Save() && unread->IsUntouched());
    unread.reset();
    CHECK(third.Save());
    ExpectFile(__LINE__, rest("20", "0"));
}
#endif

int main() {
    const fs::path folder = fs::temp_directory_path() / ("fsw_settings_ini_" + std::to_string(std::random_device{}()));
    fs::create_directories(folder / "config");
    g_File = folder / "config" / "game.ini";
    TestMissing();
    TestWhole();
    TestDamaged();
    TestUnwritable();
#ifndef _WIN32
    TestUnread(Unread::LOOK);
    TestUnread(Unread::READ);
#endif
    fs::remove_all(folder);
    std::printf("%d failures\n", failures);
    return failures != 0;
}
