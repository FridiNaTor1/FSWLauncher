// Cinematics, campaigns, the menu's animation and the sound banks: made-up files, damaged ones, every file of the build.
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <ranges>
#include <set>
#include <string>

#include "import/campaign.h"
#include "import/cinematic.h"
#include "import/menuanim.h"
#include "import/ps2disc.h"
#include "import/simulation.h"
#include "import/sound.h"
#include "test_pak.h"

using namespace fswth::test;
namespace fs = std::filesystem;
using fsw::import::xbox::SoundBank;
using fsw::import::xbox::WaveBank;

namespace {
uint32_t Name(const char* s) { return CalcLowerCRC(s); }
Buffer AnimSet(uint32_t name) {  // one bone, no clips
    Writer w;
    w.words({name, 1, 0, 0, 5}).floats({0, 0, 0, 1, 0, 0, 0});
    return w.b;
}
// A bank "tst" with one cue that plays wave 1 of "wav"; `crcs`: the cue's name is only a CRC.
Buffer Bank(bool crcs) {
    Writer w;
    w.u32(kSoundBank).u16(11);
    w.b.resize(56 + 40);
    auto u16 = [&](size_t at, unsigned v) { w.b[at] = uint8_t(v), w.b[at + 1] = uint8_t(v >> 8); };
    Put(w.b, 8, 96);
    Put(w.b, 16, 112), Put(w.b, 20, 112);
    u16(28, 1), u16(30, 1), u16(34, 1);
    std::memcpy(&w.b[40], "tst", 3);
    Put(w.b, 56 + 4, 112);
    Put(w.b, 56 + 16, 0x7ffffff);
    Put(w.b, 76, 1), w.b[76 + 8] = 1, w.b[76 + 11] = 8;
    std::memcpy((w.b.resize(112), &w.b[96]), "wav", 3);
    if (crcs) w.chars("CRC").u8(0).u32(0xdeadbeef);
    else w.chars("beep").u8(0);
    return w.align(4).b;
}
void SoundRules() {
    auto wave = [](unsigned bank, unsigned index) { return bank == 0 ? index + 100 : 0; };
    SoundBank bank;
    std::string error;
    CHECK(ReadSoundBank(Bank(false), Name("tst"), wave, bank, &error) && bank.name == "tst" && bank.waveBanks.size() == 1);
    CHECK(bank.cues.size() == 1 && bank.cues[0].crc == Name("tst::beep") && bank.cues[0].sounds.at(0).plays.at(0).wave == 101);
    CHECK(ReadSoundBank(Bank(true), Name("tst"), wave, bank, &error) && bank.cues.at(0).crc == 0xdeadbeef);
    for (bool crcs : {false, true}) Damage(Bank(crcs), [&](Bytes f) { return ReadSoundBank(f, 1, wave, bank); }, 20000, false);
    for (size_t n = 0; n < 96; ++n) CHECK(!ReadSoundBank(Bytes(Bank(true)).first(n), 1, wave, bank));

    TestPak t;
    const Buffer data = Bank(true);
    t.sys.resize(0x400 + data.size());
    std::copy(data.begin(), data.end(), t.sys.begin() + 0x400);
    t.table(SOUND_BANK, 12, 0x3e0, 2);
    Put(t.sys, 0x3e0, 77), Put(t.sys, 0x3e4, uint32_t(data.size())), Put(t.sys, 0x3e8, 0x400);
    Put(t.sys, 0x3ec, 78);
    WldPak pak;
    std::vector<PakSoundBank> banks;
    CHECK(pak.load(t.file(false)) && ReadPakSoundBanks(pak, banks) && banks.size() == 1 && banks[0].nameCrc == 77);
    Put(t.sys, 0x3e4, uint32_t(data.size() + 1000));
    CHECK(pak.load(t.file(false)) && !ReadPakSoundBanks(pak, banks));
}

Buffer Cinema() {
    Writer text;
    text.u16('H').u16('i').u16(0);
    Writer scene;
    CinHeader h{};
    h.csvLen = 5, h.lngCount = 2;
    h.languages[0] = {Name("English"), 8, 6}, h.languages[1] = {Name("German"), 0, 0};
    scene.record(h).chars("a,b\n").u8(0).align(4).bytes(AnimSet(1)).bytes(AnimSet(2));
    scene.u32(1).u32(0x11).u32(2).u32(0x21).u32(0x22);
    scene.words({1, 1, 1, 0}).words({Name("vo.one"), 0, 0}).words({Name("vo"), 3}).u8(9).u8(8);
    Writer w;
    const uint32_t at = 16, toc = uint32_t(at + scene.b.size() + 3) & ~3u;
    w.words({7, toc}).bytes(text.b).align(16).bytes(scene.b).align(4);
    w.u32(4).chars("x.c").u8(0).u32(0);
    w.u32(1).record(CinDescriptor{Name("scene"), int32_t(at), int32_t(scene.b.size()), 0});
    w.u32(1).record(RuleIdle{1, 2, 3, 4, 5}).u32(1).record(RuleTrigger{6, 7, 8}).u32(0).u32(0);
    w.u32(24).record(OngoingDescriptor{9, 1, 2, 1, 1}).u32(0x31).u32(0x32);
    const Buffer bank = Bank(true);
    w.u32(2048 + 16).u32(uint32_t(bank.size())).align(2048).words({1, 2, 3, 4}).bytes(bank);
    return w.b;
}
// CinematicFile::unpackClips: the same scenes, and no clip that is packed
bool SameUnpacked(const Buffer& data) {
    Buffer whole = data;
    CinematicFile a, b;
    if (!CinematicFile::unpackClips(whole) || !a.read(data) || !b.read(whole) || a.entries.size() != b.entries.size()) return false;
    if (a.waveBank.size() != b.waveBank.size() || a.soundBank.size() != b.soundBank.size()) return false;
    for (size_t i = 0; i < a.entries.size(); ++i) {
        Cinematic x, y;
        if (!CinematicFile::open(a.entries[i], "English", x) || !CinematicFile::open(b.entries[i], "English", y)) return false;
        if (x.nameCrc != y.nameCrc || x.script != y.script || x.triggers != y.triggers || x.conditions != y.conditions || x.voice.lines.size() != y.voice.lines.size()) return false;
        for (const auto& [from, to] : {std::pair{&x.soldierAnims, &y.soldierAnims}, std::pair{&x.civilianAnims, &y.civilianAnims}}) {
            if (from->nameCrc != to->nameCrc || from->bones.size() != to->bones.size() || from->clips.size() != to->clips.size()) return false;
            for (size_t k = 0; k < from->clips.size(); ++k) {
                const auto &f = from->clips[k], &t = to->clips[k];
                Buffer keys(f.unpackedSize);
                if (!UnpackClipData(f, keys) || t.compressed || t.nameCrc != f.nameCrc || t.primary != f.primary || t.duration != f.duration) return false;
                if (t.packed.size() < keys.size() || t.packed.size() % 4 || !std::equal(keys.begin(), keys.end(), t.packed.begin())) return false;
            }
        }
    }
    return true;
}
void CinematicRules() {
    const Buffer f = Cinema();
    CinematicFile file;
    std::string error;
    const bool good = file.read(f, &error);
    CHECK(good);
    if (!good) return void(std::cerr << error << "\n");
    CHECK(file.sources.size() == 1 && file.sources[0] == "x.c" && file.entries.size() == 1 && file.find(Name("scene")) && !file.find(1));
    CHECK(file.soldierIdles.at(0).headTweak == 5 && file.soldierTriggers.at(0).outIdle == 8 && file.civilianIdles.empty());
    CHECK(file.ongoing.at(0).required.at(0) == 0x31 && file.ongoing[0].unrequired.at(0) == 0x32 && file.findOngoing(0) && !file.findOngoing(4));
    CHECK(file.waveBank.size() == 16 && U32(file.soundBank, 0) == kSoundBank);
    Cinematic c;
    for (const char* language : {"English", "German", "Klingon"}) {
        const bool open = CinematicFile::open(file.entries[0], language, c, &error);
        CHECK(open);
        if (!open) return void(std::cerr << error << "\n");
        CHECK(c.script == "a,b\n" && c.soldierAnims.nameCrc == 1 && c.civilianAnims.nameCrc == 2 && c.triggers.at(0) == 0x11 && c.conditions.at(1) == 0x22);
        CHECK(c.voice.lines.at(0).text == u"Hi" && c.voice.lines[0].lip.size() == 2 && c.voice.variations.at(Name("vo")) == 3);
    }
    CHECK(SameUnpacked(f));
    // The PS2's file says which of the ways to say a line it has: here .1 and .2
    Buffer ps2 = f;
    CinematicFile::fromPs2(ps2);
    CHECK(file.read(ps2) && CinematicFile::open(file.entries[0], "English", c) && c.voice.variations.at(Name("vo")) == 2);
    const VOVariations three(3), some(1u << 31 | 5u << 16 | 0b10010);
    CHECK(three.count == 3 && three.pick(3) == 3 && some.count == 5);
    CHECK(some.pick(1) == 2 && some.pick(2) == 2 && some.pick(3) == 2 && some.pick(4) == 5 && some.pick(5) == 5);
    Damage(f, [&](Bytes bad) {
        const bool ok = file.read(bad);
        for (size_t i = 0; ok && i < file.entries.size(); ++i) CinematicFile::open(file.entries[i], "English", c);
        return ok;
    });
}

Buffer Campaign() {
    Writer data, keys;
    CamChapter chapter{};
    chapter.displayName = Name("c"), chapter.levelCount = 1, chapter.paramCount = 1;
    CamLevel level{};
    std::memcpy(level.file, "lvl", 4);
    level.count = 1, level.imageCount = 2, level.waveSize = 3, level.soundSize = 5;
    const Buffer picture(32, 0x55);  // 8 x 8 DXT1
    Writer briefing;
    briefing.bytes(picture).chars("wavsound").align(64);
    level.offset = 1024, level.size = int32_t(briefing.b.size()), level.crc = int32_t(Crc(briefing.b));
    CamFaction faction{};
    faction.count = 1;
    data.record(chapter).record(level).record(CamParam{}).record(faction).record(CamSlot{1, 2, 3, 1});
    keys.u32(Name("ui.a")).u32(0).u32(Name("vo.a")).u32(0).u32(0).u8(1).u8(2);
    Writer text, toc;
    text.u16('A').u16(0).u16('B').u16('c').u16(0);
    toc.words({Name("English"), 900, uint32_t(text.b.size()), Crc(text.b)});
    CamCampaign h{};
    h.version = 11, h.size = int32_t(data.b.size() + keys.b.size());
    h.chapterCount = h.levelCount = h.paramCount = h.factionCount = h.slotCount = 1;
    h.uiKeyCount = h.voKeyCount = 1, h.voTagSize = 2, h.lngCount = 1, h.language = 880;
    h.imageWidth = h.imageHeight = 8, h.firstImages = 960;
    h.crcData = int32_t(Crc(data.b)), h.crcKeys = int32_t(Crc(keys.b)), h.crcLngTOC = int32_t(Crc(toc.b)), h.crcImages = int32_t(Crc(picture));
    h.crcHeader = int32_t(CalcCRC(&h, sizeof h));
    Writer w;
    w.record(h).bytes(data.b).bytes(keys.b);
    CHECK(w.b.size() <= 880);
    w.b.resize(880), w.bytes(toc.b), w.b.resize(900), w.bytes(text.b), w.b.resize(960), w.bytes(picture), w.b.resize(1024);
    return w.bytes(briefing.b).b;
}
void CampaignRules() {
    const Buffer f = Campaign();
    CampaignFile c;
    std::string error;
    const bool good = c.read(f, &error);
    CHECK(good);
    if (!good) return void(std::cerr << error << "\n");
    CHECK(FixedString(c.levels.at(0).file) == "lvl" && c.slots.at(0).optional && c.briefings.at(0).images.size() == 2);
    CHECK(c.briefings[0].waveBank.size() == 3 && c.briefings[0].soundBank.size() == 5 && c.briefings[0].soundBank[0] == 's');
    UIText ui;
    VOText vo;
    CHECK(c.texts("French", ui, vo) && ui.find("ui.a") && *ui.find("ui.a") == u"A" && vo.lines.at(0).text == u"Bc" && vo.lines[0].lip.size() == 2);
    fsw::render::TextureImage image;
    CHECK(c.image(c.briefings[0].images[1], image) && image.width == 8);
    Damage(f, [&](Bytes bad) { return c.read(bad) && c.texts("English", ui, vo); });
    // with the CRCs put right again, so that the damage gets past them
    std::mt19937 random(3);
    for (int round = 0; round < 20000; ++round) {
        Buffer bad = f;
        for (int k = 0; k < 2; ++k) bad[size_t(random() % 160)] = uint8_t(random());
        Put(bad, 0, 11), Put(bad, 8, 0);
        Put(bad, 8, CalcCRC(bad.data(), 160));
        if (c.read(bad)) (void)c.texts("English", ui, vo);
    }
    const std::string list = "One.cam\r\nTwo.cam\r\n\r\n";
    CHECK((ReadCampaignList({reinterpret_cast<const uint8_t*>(list.data()), list.size()}) == std::vector<std::string>{"One.cam", "Two.cam"}));
}
void MenuAnimationRules() {
    Writer w;
    w.record(MenuAnimHeader{300, 2, 1, 1});
    w.record(CImageItem{1, 1, 0, 0, 2, 0}).record(CImageItem{2, 0, 0, 0, 1, 0});
    for (int i = 0; i < 3; ++i) w.record(CImageKey{i * 10, 0, 0, 1, 1, float(i)});
    w.record(CTransitionKey{5, 6, 1, 0, 1}).record(CSoundKey{7, 8, 9});
    MenuAnimation m;
    CHECK(m.read(w.b) && m.duration == 300 && m.items.size() == 2 && m.items[1].keys.at(0)._Alpha == 2 && m.sounds.at(0)._BankSound == 9);
    Damage(w.b, [&](Bytes f) { return m.read(f); });
}

Buffer ReadAll(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

struct Waves {  // the banks a sound bank can name, by lower-case name
    struct Bank { std::string where; WaveBank bank; };
    std::map<std::string, Bank> banks;
    std::map<int, size_t> codecs;
    size_t waves = 0;
    bool add(const std::string& where, Bytes head, uint64_t length, Bytes whole) {
        Bank b{where, {}};
        if (!fsw::import::xbox::ReadWaveBank(head, length, b.bank)) return false;
        for (const auto& e : b.bank.entries) {
            ++waves, ++codecs[int(e.format & 3)];
            if (!fsw::import::xbox::WaveFrames(e.size, e.format)) return std::cerr << where << ": a wave of " << e.size << " bytes in format " << std::hex << e.format << std::dec << "\n", false;
            fsw::audio::SoundData sound;
            if (!whole.empty() && !fsw::import::xbox::DecodeWave(Sub(whole, b.bank.dataOffset + size_t(e.offset), e.size), e.format, sound))
                return std::cerr << where << ": a wave was not decoded\n", false;
        }
        std::string key = b.bank.name;
        for (char& c : key) c = char(std::tolower(static_cast<unsigned char>(c)));
        banks[key] = std::move(b);
        return true;
    }
};
struct Sounds {
    size_t banks = 0, cues = 0, plays = 0, silent = 0, missing = 0;
    std::map<int, int> markers;
    std::set<std::string> absent;
    bool add(const std::string& where, uint32_t crcName, Bytes data, const Waves& waves, std::set<uint32_t>* names = nullptr) {
        SoundBank bank;
        if (!fsw::import::xbox::ReadSoundBankNames(data, bank)) return std::cerr << where << ": not a sound bank\n", false;
        std::vector<const WaveBank*> from;
        for (const auto& n : bank.waveBanks) {
            std::string key = n;
            for (char& c : key) c = char(std::tolower(static_cast<unsigned char>(c)));
            const auto it = waves.banks.find(key);
            from.push_back(it == waves.banks.end() ? nullptr : &it->second.bank);
            if (!from.back()) absent.insert(n);
        }
        std::string error;
        const bool good = ReadSoundBank(data, crcName, [&](unsigned b, unsigned i) -> uint32_t {
            if (b < from.size() && from[b] && i < from[b]->entries.size()) return 1;
            if (b < from.size() && from[b]) ++missing;
            return b < from.size() && !from[b] ? 1 : 0;
        }, bank, &error);
        if (!good) return std::cerr << where << ": " << error << "\n", false;
        ++banks;
        for (const auto& c : bank.cues) {
            ++cues;
            if (names) names->insert(c.crc);
            size_t n = 0;
            for (const auto& s : c.sounds) n += s.plays.size();
            plays += n, silent += !n;
        }
        for (auto [type, n] : bank.markers) markers[type] += n;
        return true;
    }
};
// The banks in Audio/ that every level can name.
void DiscWaves(const fs::path& root, Waves& waves) {
    size_t files = 0;
    for (const auto& e : fs::directory_iterator(root / "audio")) {
        CHECK(e.path().extension() == ".xwb");
        std::ifstream in(e.path(), std::ios::binary);
        Buffer head(fsw::import::xbox::kWaveBankHeader);
        in.read(reinterpret_cast<char*>(head.data()), std::streamsize(head.size()));
        head.resize(fsw::import::xbox::WaveBankDirectorySize(head));
        in.seekg(0);
        in.read(reinterpret_cast<char*>(head.data()), std::streamsize(head.size()));
        ++files;
        if (head.empty() || !waves.add(e.path().filename().string(), head, e.file_size(), {})) ++failures, std::cerr << e.path().filename() << " was not read\n";
    }
    CHECK(files == 19);
}
}  // namespace

void SceneRules() {
    SoundRules();
    CinematicRules();
    CampaignRules();
    MenuAnimationRules();
}

void SoundData(const std::string& name, const WldPak& pak, const fs::path& root) {
    static Waves disc;
    if (disc.banks.empty()) {
        DiscWaves(root, disc);
        std::cout << "audio: " << disc.banks.size() << " wave banks, " << disc.waves << " waves\n";
    }
    Waves waves = disc;
    waves.waves = 0;
    for (const char* file : {"ingame-mem.xwb", "shell-mem.xwb", "ui-mem.xwb"})
        if (const auto* f = pak.findFile(file)) CHECK(waves.add(name + "/" + file, f->data, f->data.size(), f->data));
    std::vector<PakSoundBank> banks;
    std::string error;
    CHECK(ReadPakSoundBanks(pak, banks, &error));
    Sounds sounds;
    for (const auto& b : banks) CHECK(sounds.add(name, b.nameCrc, b.data, waves));
    CHECK(!sounds.missing);
    std::cout << name << ": " << waves.waves << " waves of its own, " << banks.size() << " of " << pak.count(SOUND_BANK) << " sound banks, "
              << sounds.cues << " cues, " << sounds.plays << " plays, " << sounds.silent << " silent cues; wave banks not on the disc:";
    for (const auto& a : sounds.absent) std::cout << " " << a;
    std::cout << "; events not played yet:";
    for (auto [type, n] : sounds.markers) std::cout << " type " << type << " x" << n;
    std::cout << "\n";
}

// What the scenes of a level name of its static props is alike in every copy: the prop counts, and so does the place below it
// that men go to or play a clip from. A sound at a prop is only heard.
void ScenePlaceData(const std::string& name, const WldPak& pak, const fs::path& root) {
    ObjectTree tree;
    std::vector<StaticProp> props;
    CHECK(tree.read(pak) && ReadStaticProps(pak, props));
    std::multimap<uint32_t, int> named;
    for (const auto& p : props) named.emplace(p.record.name, tree.find(p.objectOffset));
    const std::set<uint32_t> common(pak.commonObjects().begin(), pak.commonObjects().end());
    const std::string level(LevelName(pak));
    size_t places = 0;
    for (const std::string& file : {level, std::string("common")}) {
        if (level.empty()) continue;
        const Buffer data = ReadInstalled(root, "cinematics/" + file + ".cin");
        CinematicFile cinematics;
        std::string error;
        CHECK(cinematics.read(data, &error));
        for (const auto& entry : cinematics.entries) {
            Cinematic scene;
            if (!CinematicFile::open(entry, kTextLanguages[0], scene, &error)) continue;  // DiscData reports it
            for (const auto row : std::views::split(scene.script, '\n')) {
                const std::string_view line(row.begin(), row.end());
                std::vector<uint32_t> cells;  // name, action, actor, move, object, place, ...
                for (const auto cell : std::views::split(line, ',')) cells.push_back(CalcLowerCRC(std::string(cell.begin(), cell.end()).c_str()));
                if (cells.size() < 6 || cells[1] == Name("SOUND_ATTACHED")) continue;
                const bool locator = cells[1] == Name("MOVE_TO_LOCATOR") || cells[1] == Name("ANIMATE_FROM_LOCATOR");
                for (size_t c = 2; c < cells.size(); ++c)
                    for (auto [p, end] = named.equal_range(cells[c]); p != end; ++p) {
                        bool alike = common.contains(uint32_t(p->second));
                        const auto below = [&](int object, auto&& self) -> void {
                            const Object& o = tree.objects[size_t(object)];
                            if (o.nameCrc == cells[5]) alike &= common.contains(uint32_t(object)), ++places;
                            for (int child = o.child; child >= 0; child = tree.objects[size_t(child)].sibling) self(child, self);
                        };
                        if (locator && c == 4) below(p->second, below);
                        if (!alike) ++failures, std::cerr << name << ": a scene names a prop that not every copy has alike: " << line << "\n";
                    }
            }
        }
    }
    if (places) std::cout << name << ": scenes send men to " << places << " places below props\n";
}

// The files outside the paks: Cinematics, Campaigns, us.sku. `names`: every name the paks list.
void DiscData(const fs::path& root, const WldPak& shell) {
    std::string error;
    size_t files = 0;
    for (const auto& e : fs::directory_iterator(root / "cinematics")) {
        const std::string name = e.path().filename().string();
        CHECK(e.path().extension() == ".cin");
        const Buffer data = ReadAll(e.path());
        CinematicFile file;
        ++files;
        if (!file.read(data, &error)) { ++failures, std::cerr << name << ": " << error << "\n"; continue; }
        CHECK(SameUnpacked(data));
        size_t lines = 0, clips = 0, conditions = 0, texts = 0;
        for (const auto& entry : file.entries)
            for (const char* language : kTextLanguages) {
                Cinematic c;
                if (!CinematicFile::open(entry, language, c, &error)) { ++failures, std::cerr << name << ": scene " << std::hex << entry.record.name << std::dec << ": " << error << "\n"; break; }
                lines += c.voice.lines.size();
                for (const auto& l : c.voice.lines) texts += !l.text.empty();
                if (language != kTextLanguages[0]) continue;
                conditions += c.conditions.size(), clips += c.soldierAnims.clips.size() + c.civilianAnims.clips.size();
                fsw::scene::AnimationSet set;
                if (!UnpackSet(c.soldierAnims, set, &error) || !UnpackSet(c.civilianAnims, set, &error)) ++failures, std::cerr << name << ": " << error << "\n";
            }
        Waves waves;
        Sounds sounds;
        if (!file.waveBank.empty()) CHECK(waves.add(name, file.waveBank, file.waveBank.size(), file.waveBank));
        if (!file.soundBank.empty()) CHECK(sounds.add(name, Name(waves.banks.empty() ? "" : waves.banks.begin()->second.bank.name.c_str()), file.soundBank, waves));
        CHECK(!sounds.missing);
        std::cout << name << ": " << file.entries.size() << " scenes, " << lines << " lines in 4 languages (" << texts << " with text), " << clips << " clips, "
                  << conditions << " condition words, " << file.ongoing.size() << " ongoing dialogs, " << waves.waves << " waves, " << sounds.cues
                  << " cues; not used: " << file.sources.size() << " source names\n";
    }
    CHECK(files == 21);

    files = 0;
    std::set<std::string> listed, there;
    for (const auto& n : ReadCampaignList(ReadAll(root / "campaigns" / "campaigns.ini"))) listed.insert(n);
    for (const auto& e : fs::directory_iterator(root / "campaigns")) {
        const std::string name = e.path().filename().string();
        if (name == "campaigns.ini") continue;
        there.insert(name);
        const Buffer data = ReadAll(e.path());
        CampaignFile file;
        ++files;
        if (!file.read(data, &error)) { ++failures, std::cerr << name << ": " << error << "\n"; continue; }
        size_t images = 0, cues = 0, waveCount = 0;
        for (size_t i = 0; i < file.levels.size(); ++i) {
            const auto& b = file.briefings[i];
            for (Bytes image : b.images) {
                fsw::render::TextureImage out;
                CHECK(file.image(image, out));
                ++images;
            }
            Waves waves;
            Sounds sounds;
            if (!b.waveBank.empty()) CHECK(waves.add(name, b.waveBank, b.waveBank.size(), b.waveBank));
            if (!b.soundBank.empty()) CHECK(sounds.add(name, Name("campaign"), b.soundBank, waves));
            CHECK(!sounds.missing);
            cues += sounds.cues, waveCount += waves.waves;
            const std::string level(FixedString(file.levels[i].file));
            bool found = false;
            for (const auto& p : fs::directory_iterator(root / "chapters")) found |= Name(p.path().stem().string().c_str()) == Name(fs::path(level).stem().string().c_str());
            if (!found) std::cout << name << ": level \"" << level << "\" has no pak\n";
        }
        UIText ui;
        VOText vo;
        for (const char* language : kTextLanguages) CHECK(file.texts(language, ui, vo, &error));
        std::cout << name << ": \"" << FixedString(file.header.saveName) << "\", " << file.chapters.size() << " chapters (" << file.header.mpchapters
                  << " multiplayer), " << file.levels.size() << " levels, " << file.factions.size() << " factions, " << file.slots.size() << " slots, "
                  << file.params.size() << " parameters, " << ui.lines.size() << " texts, " << vo.lines.size() << " voice lines, " << images << " pictures, "
                  << waveCount << " waves, " << cues << " cues\n";
    }
    CHECK(files == 9);
    for (const auto& n : listed) if (!there.contains(n)) std::cout << "campaigns.ini names " << n << ", which is not there\n";
    for (const auto& n : there) if (!listed.contains(n)) std::cout << n << " is not in campaigns.ini\n";

    const auto* mbk = shell.findFile("Shell.mbk");
    MenuAnimation animation;
    CHECK(mbk && animation.read(mbk->data, &error));
    std::cout << "Shell.mbk: " << animation.duration / 30.f << " s, " << animation.items.size() << " pictures, " << animation.transitions.size()
              << " transitions, " << animation.sounds.size() << " sounds\n";
}
