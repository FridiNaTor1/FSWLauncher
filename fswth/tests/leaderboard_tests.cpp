// What waits for the leaderboards: its form in the profile, the digest the other players' machines hand in, and the place a
// save has for what the mission began as. No game data and no server needed (the pages: th_net_tests onlineboards).
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <SDL_main.h>

#include "fswth/network/leaderboards.h"
#include "fswth/utility/CBitStream.h"

using namespace fswth;

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
            failures++; \
        } \
    } while (0)

// The example of WarriorSpy's PROTOCOL.md
static void TestWitness() {
    leaderboards::BoardResult result;
    result.session = std::string(16, '\x07');
    result.board = 12;
    result.columns = {850, 1, 0};
    result.counters = {1, 0, 3};
    CHECK(fsw::warriorspy::boardWitness(0x01020304, result) == std::string("\0\0\0\0\x01\x02\x03\x04", 8) + "\x60\x5d\xcb\x04\xdb\x7c\xcd\xba");
}

static bool Same(const leaderboards::Waiting &a, const leaderboards::Waiting &b) {
    return a.account == b.account && a.host == b.host && a.made == b.made && a.result.id == b.result.id
            && a.result.board == b.result.board && a.result.columns == b.result.columns && a.result.counters == b.result.counters
            && a.result.seconds == b.result.seconds && a.result.content == b.result.content && a.result.session == b.result.session
            && a.result.witness == b.result.witness;
}

static void TestWaiting() {
    std::vector<leaderboards::Waiting> all;
    for (size_t i = 0; i < leaderboards::kMostWaiting; i++) {
        leaderboards::Waiting entry;
        entry.account = static_cast<int>(1000000 + i);
        entry.host = i % 2 ? "warriorspy.example" : "127.0.0.1";
        entry.made = 0x80000000u + static_cast<uint32_t>(i);
        entry.result.id.fill(static_cast<uint8_t>(i));
        entry.result.board = static_cast<uint32_t>(i % 8 ? 11 + i % 8 : 0);
        entry.result.columns = {100, 999, 0, 1, 2, 3};
        entry.result.counters.assign(32, 999);
        entry.result.counters[i % 32] = 0;
        entry.result.seconds = 100000;
        entry.result.content = "0123abcd";
        entry.result.session = std::string(16, static_cast<char>(i));
        entry.result.witness = std::string(7 * 16, static_cast<char>(255 - i));
        all.push_back(entry);
    }
    CBitStream stream(64 * 1024);
    leaderboards::Write(all, stream);
    CHECK(stream.TellBit() < 64 * 1024 * 8 - 0xb0);  // with the signature behind it
    stream.SeekBit(0);
    std::vector<leaderboards::Waiting> read = leaderboards::Read(stream);
    CHECK(read.size() == all.size());
    CHECK(std::equal(all.begin(), all.end(), read.begin(), read.end(), Same));

    CBitStream none(64), other(64);
    std::memset(none.GetBuffer(), 0, 64);
    CHECK(leaderboards::Read(none).empty());
    leaderboards::Write({}, other);
    other.SeekBit(0);
    CHECK(leaderboards::Read(other).empty());
}

// The end of a save's buffer, before the signature: written without moving the place where the save goes on
static void TestSave() {
    std::vector<unsigned char> buffer(1000, 0);
    CBitStream stream(buffer.data(), 1000, false);
    stream.SeekBit(4003);
    leaderboards::Run run, read;
    CHECK(!leaderboards::ReadRun(stream, read) && !read.bOnline);
    run.id = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 255};
    run.bOnline = true;
    CHECK(leaderboards::WriteRun(stream, run));
    CHECK(leaderboards::ReadRun(stream, read) && read.id == run.id && read.bOnline);
    CHECK(stream.TellBit() == 4003);
    const size_t begin = 1000 - 22 - 24;
    CHECK(std::all_of(buffer.begin(), buffer.begin() + begin, [](unsigned char byte) { return byte == 0; }));
    // Byte by byte, for a save goes from one machine to the other
    CHECK(!std::memcmp(buffer.data() + begin, "RUN1\1\2\3\4\5\6\7\10\11\12\13\14\15\16\17\377\0\0\0\1", 24));
    CHECK(std::all_of(buffer.end() - 22, buffer.end(), [](unsigned char byte) { return byte == 0; }));

    std::vector<unsigned char> full(1000, 0xaa);
    CBitStream crowded(full.data(), 1000, false);
    crowded.SeekBit(static_cast<uint32_t>(begin * 8 + 1));
    CHECK(!leaderboards::WriteRun(crowded, run));
    CHECK(std::all_of(full.begin(), full.end(), [](unsigned char byte) { return byte == 0xaa; }));
}

int main(int, char **) {
    TestWitness();
    TestWaiting();
    TestSave();
    std::printf("%d failures\n", failures);
    return failures != 0;
}
