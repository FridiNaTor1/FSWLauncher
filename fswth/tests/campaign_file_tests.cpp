// The campaigns' files as the game reads them, one part at a time, against the whole file: lists, the texts of every language, each
// level's pictures and briefing. Then a file with its parts in another order, and damaged ones.
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "fswth/import/campaign.h"
#include "fswth/import/ps2disc.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroDirectFile.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/runtime/files.h"
#include "fswth/tests/driver.h"
#include "fswth/utility/LocationStrings.h"

namespace fs = std::filesystem;
using namespace fswth;
using Buffer = std::vector<uint8_t>;

static int g_failures, g_files, g_parts;
#define CHECK(x) ((x) ? void(0) : void((g_failures++, std::cerr << "FAILED: " #x " in line " << __LINE__ << "\n")))

// How much this program has read so far; 0 where the system doesn't count it
static uint64_t BytesRead() {
#ifdef __linux__
    std::ifstream io("/proc/self/io");
    std::string word;
    uint64_t bytes = 0;
    return io >> word >> bytes ? bytes : 0;
#else
    return 0;
#endif
}

static bool Same(const void *p, import::Bytes bytes) {
    g_parts++;
    return p && !std::memcmp(p, bytes.data(), bytes.size());
}

// FreeBriefing would go to the sound engine, which isn't there
static void Drop(CCampaign &campaign) {
    delete[] campaign._BriefingData;
    campaign._BriefingData = nullptr;
    campaign._CurLevel = -1;
}

static int Load(const std::string &name, CCampaign (&campaigns)[16]) {
    ZeroDirectFile file(name.c_str(), true, false);
    return file.IsValid() ? CCampaign::ReadCampaign(file, name.c_str(), campaigns, 16, nullptr) : 0;
}

// bFrontOnly: to load the campaign, the pictures aren't read
static void Compare(const std::string &name, const Buffer &whole, bool bFrontOnly) {
    import::CampaignFile file;
    std::string error;
    CHECK(file.read(whole, &error));
    if (!error.empty())
        return void(std::cerr << name << ": " << error << "\n");
    g_files++;
    for (int language = 0; language < LANGUAGE_COUNT; language++) {
        LocationSetConsoleLanguage(static_cast<TLanguage>(language));
        CCampaign campaigns[16];
        const uint64_t before = BytesRead();
        const int count = Load(name, campaigns);
        CHECK(!bFrontOnly || BytesRead() - before <= 0x20000);
        CHECK(count > 0);
        if (!count)
            return;
        const CamData &data = *campaigns[0]._Data;
        CHECK(!std::memcmp(&data._Campaign, &file.header, sizeof file.header));
        import::UIText ui;
        import::VOText voice;
        CHECK(file.texts(LocationGetLanguageName(LocationCurrLanguage()), ui, voice));
        for (const auto &[key, text] : ui.lines)
            CHECK(data.GetString(CRC(static_cast<int>(key))) == text);
        for (const auto &line : voice.lines) {
            const VOLine *found = data.FindVOLine(CRC(static_cast<int>(line.key)));
            CHECK(found && found->text == line.text && Same(found->lipData, line.lip));
        }
        if (language)
            continue;
        for (int i = 0; i < count; i++) {
            CCampaign &campaign = campaigns[i];
            CHECK(campaign.LoadFirstImages());
            for (int k = 0; k < campaign._LevelCount; k++) {
                const CamLevel &level = campaign._Levels[k];
                CHECK(campaign.LoadBriefing(k) && Same(campaign._BriefingData, import::Bytes(whole).subspan(size_t(level.offset), size_t(level.size))));
                CHECK(Same(campaign.GetImage(k, 0), file.briefings[size_t(k)].images[0]));
                const auto &briefing = file.briefings[static_cast<size_t>(&level - data._Levels)];
                for (int n = 1; n < level.imageCount; n++)
                    CHECK(Same(campaign.GetImage(k, n), briefing.images[size_t(n)]));
                if (level.soundSize)
                    CHECK(Same(static_cast<char *>(campaign.GetBriefingAnimation()) - level.soundSize, briefing.soundBank));
                Drop(campaign);
            }
        }
    }
    LocationSetConsoleLanguage(static_cast<TLanguage>(0));
}

template <typename T>
static T &At(Buffer &file, size_t offset) {
    return *reinterpret_cast<T *>(file.data() + offset);
}

// The same campaign with its texts behind the pictures
static Buffer Reorder(const Buffer &whole) {
    import::CamCampaign header;
    std::memcpy(&header, whole.data(), sizeof header);
    const size_t lists = sizeof header + size_t(header.size), moved = (size_t(header.firstImages) - lists) & ~size_t{3};
    Buffer out(whole.begin(), whole.begin() + ptrdiff_t(lists));
    out.insert(out.end(), whole.begin() + ptrdiff_t(lists + moved), whole.end());
    const size_t toc = out.size();
    out.insert(out.end(), whole.begin() + header.language, whole.begin() + header.firstImages);
    for (int i = 0; i < header.lngCount; i++)
        At<int>(out, toc + size_t(i) * 16 + 4) += int(toc) - header.language;
    const size_t levels = sizeof header + size_t(header.chapterCount) * sizeof(import::CamChapter);
    for (int i = 0; i < header.levelCount; i++)
        At<import::CamLevel>(out, levels + size_t(i) * sizeof(import::CamLevel)).offset -= int(moved);
    header.language = int(toc);
    header.firstImages -= int(moved);
    header.crcLngTOC = int(CalcCRC(out.data() + toc, size_t(header.lngCount) * 16));
    header.crcData = int(CalcCRC(out.data() + sizeof header, levels - sizeof header + size_t(header.levelCount) * sizeof(import::CamLevel) +
            size_t(header.paramCount) * sizeof(import::CamParam) + size_t(header.factionCount) * sizeof(import::CamFaction) +
            size_t(header.slotCount) * sizeof(import::CamSlot)));
    header.crcHeader = 0;
    header.crcHeader = int(CalcCRC(&header, sizeof header));
    std::memcpy(out.data(), &header, sizeof header);
    return out;
}

static const std::string OWN = "D:\\campaigns\\Own.cam";

static void Write(const Buffer &file) {
    std::ofstream(files::DataFolder() / "campaigns" / "Own.cam", std::ios::binary).write(reinterpret_cast<const char *>(file.data()), std::streamsize(file.size()));
}

// A damaged part is missing, and nothing else
static void Damage(const Buffer &whole) {
    import::CampaignFile file;
    if (!file.read(whole))
        return;
    const auto with = [&](size_t at, int campaignsWanted, bool images, bool briefing) {
        Buffer bad = whole;
        bad[at] ^= 0x10;
        Write(bad);
        CCampaign campaigns[16];
        const int count = Load(OWN, campaigns);
        CHECK((count > 0) == (campaignsWanted > 0));
        if (count) {
            CHECK(campaigns[0].LoadFirstImages() == images && (campaigns[0].GetImage(0, 0) != nullptr) == images);
            CHECK(campaigns[0].LoadBriefing(0) == briefing);
            Drop(campaigns[0]);
        }
    };
    const import::CamCampaign &header = file.header;
    with(20, 0, false, false);
    with(sizeof header + 9, 0, false, false);
    with(sizeof header + size_t(header.size) - 5, 0, false, false);
    with(size_t(header.language) + 5, 0, false, false);
    with(size_t(header.firstImages) + 1000, 1, false, true);
    with(size_t(file.levels[0].offset) + 100, 1, true, false);
    for (size_t size : {size_t{0}, size_t{100}, sizeof header + 50, size_t(header.language) + 20, size_t(header.firstImages) + 5000, whole.size() - 10}) {
        Write(Buffer(whole.begin(), whole.begin() + ptrdiff_t(size)));
        CCampaign campaigns[16];
        const int count = Load(OWN, campaigns);
        CHECK((count > 0) == (size >= size_t(header.firstImages)));
        if (count)
            CHECK(campaigns[0].LoadFirstImages() == (size == whole.size() - 10));
    }
}

int main() {
    const char *first = std::getenv("FSW_TEST_TH_INSTALL"), *others = std::getenv("FSW_TEST_TH_COPIES");
    if (!first) {
        std::puts("skipped: no install (FSW_TEST_TH_INSTALL)");
        return 77;
    }
    std::vector<Buffer> own;
    std::istringstream installs(first + std::string(others ? ":" : "") + (others ? others : ""));
    for (std::string install; std::getline(installs, install, ':');) {
        files::SetDataFolder(install);
        for (const std::string &name : import::ReadCampaignList(import::ReadInstalled(install, "campaigns/campaigns.ini"))) {
            const Buffer whole = import::ReadInstalled(install, "campaigns/" + name);
            CHECK(!whole.empty());
            const std::string path = "D:\\campaigns\\" + name;
            Compare(path, whole, fs::exists(files::Resolve(path.c_str())));  // (what a PS2 disc has packed is unpacked whole)
            if (whole.size() < 1 << 20)
                own.push_back(whole);
        }
    }
    const fs::path folder = driver::NewUserFolder();
    fs::create_directories(folder / "campaigns");
    files::SetDataFolder(folder);
    for (const Buffer &whole : own) {
        Damage(whole);
        const Buffer other = Reorder(whole);
        Write(other);
        Compare(OWN, other, false);
    }
    std::printf("%d campaigns, %d parts compared, %d failures\n", g_files, g_parts, g_failures);
    return g_failures != 0;
}
