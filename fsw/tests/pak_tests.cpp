// PakView (level .pak tables) on a synthetic pak; `--data`: every texture of every .pak in FSW_TEST_INSTALL decodes
// (count, 0 failures), Shell.pak's surfaces / fonts / memory files resolve by name (skipped, exit 77, without it).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "bolt/mmifile.h"
#include "import/ps2/gs_memory.h"
#include "interface/font.h"
#include "main/pakview.h"
#include "ui/map_zoom.h"
#include "sound/sound_engine.h"
#include "import/ps2/texture.h"
#include "interface/crc.h"

static int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

static void put32(std::vector<uint8_t>& b, size_t o, uint32_t v) {
    for (int i = 0; i < 4; ++i) b[o + i] = uint8_t(v >> (8 * i));
}

static void Synthetic() {
    fsw::MapZoomData map;
    CHECK(!fsw::DecodeMapZoom({}, map));
    using Zoom = fsw::MapZoom;
    using Quick = Zoom::Quick;
    CHECK(Zoom::QuickLoad(0, false, true, false) == Quick::No);
    CHECK(Zoom::QuickLoad(1, false, true, false) == Quick::Shell);
    CHECK(Zoom::QuickLoad(2, true, false, false) == Quick::No);
    CHECK(Zoom::QuickLoad(3, true, false, false) == Quick::No);
    CHECK(Zoom::QuickLoad(4, false, false, false) == Quick::No);
    CHECK(Zoom::QuickLoad(1, false, false, true) == Quick::No);
    CHECK(Zoom::QuickLoad(1, false, false, false) == Quick::Mission);
    CHECK(Zoom::QuickLoad(5, false, false, false) == Quick::Mission);
    for (Quick mode : {Quick::Mission, Quick::Shell}) {
        Zoom bypass(false, mode);
        for (int i = 0; i < 149; ++i) bypass.Advance(.02f);
        CHECK(bypass.DoneZooming() && bypass.WaitingForFeedback());
        bypass.Advance(.02f);
        bypass.Advance(.02f);  // PAL float accumulation crosses three seconds on tick 151.
        CHECK(!bypass.WaitingForFeedback() && bypass.Stage() == 0);
    }
    for (bool shorter : {false, true}) {
        fsw::MapZoom zoom(shorter);
        for (int i = 0; i < 33; ++i) zoom.Advance(.02f);
        CHECK(zoom.Stage() == 0 && zoom.Fraction() > .98f);
        zoom.Advance(.02f);
        CHECK(zoom.Stage() == 1 && !zoom.DoneZooming());
        for (int i = 0; i < 400 && !zoom.DoneZooming(); ++i) {
            CHECK(!shorter || zoom.Stage() < 16);
            zoom.Advance(.02f);
        }
        CHECK(zoom.HoldingMap() && !zoom.WaitingForFeedback());
        zoom.Advance(.02f);
        CHECK(zoom.HoldingMap() && !zoom.WaitingForFeedback());
        zoom.SetDoneLoading();
        CHECK(!zoom.HoldingMap() && zoom.BlocksPause());
        for (int i = 0; i < (shorter ? 9 : 1); ++i) zoom.Advance(.02f);
        CHECK(zoom.Stage() == 21 && zoom.BlocksPause());
        zoom.Advance(0);
        CHECK(zoom.Fraction() == 0);
        for (int i = 0; i < 71; ++i) zoom.Advance(.02f);
        CHECK(zoom.Stage() == 21 && zoom.Fraction() > .99f);
        zoom.Advance(.02f);
        CHECK(zoom.Stage() == 22 && !zoom.BlocksPause());
    }
    // header 0x800, main block 0x1000 bytes at 0x800 + 0x0, texture block 0x100 bytes after it
    std::vector<uint8_t> p(0x800 + 0x1000 + 0x100);
    put32(p, 0x1c8, 0);
    put32(p, 0x178, 0x1000);
    put32(p, 0x174, 0x100);
    put32(p, 0x88, 0x100);  // one _Texture at main+0x100
    put32(p, 0x100, 1);
    put32(p, 0xa4, 0x200);  // one XBSurface at main+0x200 using it
    put32(p, 0x11c, 1);
    put32(p, 0x800 + 0x200 + 0x58, 0x100);
    put32(p, 0xf0, 0x400);  // name table: CalcStrID("button") -> surface 0
    put32(p, 0x168, 1);
    put32(p, 0x800 + 0x400, CalcStrCRC("button"));
    put32(p, 0x800 + 0x404, 0x200);
    put32(p, 0x198, 0x500);  // memory files: one, "A.CSV", 3 bytes at main+0x600
    put32(p, 0x800 + 0x500, 1);
    put32(p, 0x800 + 0x504, CalcStrCRC("A.CSV"));
    put32(p, 0x800 + 0x508, 3);
    put32(p, 0x800 + 0x50c, 0x600);
    std::memcpy(p.data() + 0x800 + 0x600, "a,b", 3);
    fsw::PakView v;
    CHECK(v.Load(p));
    CHECK(v.TextureCount() == 1 && v.SurfaceCount() == 1 && v.SurfaceTexture(0) == 0);
    CHECK(v.FindSurface("button.tga") == 0 && v.FindSurface("BUTTON") == 0 && v.FindSurface("other.tga") == -1);
    const uint8_t* data = nullptr;
    size_t size = 0;
    CHECK(v.FindMemFile("a.csv", &data, &size) && size == 3 && std::memcmp(data, "a,b", 3) == 0);
    CHECK(!v.FindMemFile("b.csv", &data, &size));
    v.KeepSurfaceNames();
    CHECK(!v.Main() && !v.TextureBlock() && v.MapZoomBlock().empty());
    CHECK(v.FindSurface("button.tga") == 0 && v.FindSurface("other.tga") == -1);
    CHECK(v.Load(p) && v.FindMemFile("a.csv", &data, &size));
    put32(p, 0x174, 0x1000000);  // blocks past the end
    fsw::PakView bad;
    CHECK(!bad.Load(p));
}

// MapZoomPlayPS2Sound 0x16ef40 and MapZoomStopPS2Sound 0x16f010.
// The final map can be held for a peer. Release all three samples on
// the first update with doneLoading, even if stage 20 lasts longer.
static void ZoomAudio(const fsw::PakView& pak) {
    MMI::InitAudio();
    CHECK(MMI::OpenBOLTLib(&MMI::mmivideo_Ptr, MMI::AudioBOLTProcs(),
                           MMI::MakePlatformFilePath("Bolt/mmividef.blt").string()));
    if (!MMI::mmivideo_Ptr) return;
    auto loaded = [] {
        int n = 0;
        for (unsigned id = 0x20003; id <= 0x20005; ++id) {
            const auto* member = MMI::SetupMemberInfo(MMI::mmivideo_Ptr, id);
            if (member && member->data) ++n;
        }
        return n;
    };
    {
        const auto baseline = fsw::render::Textures().residentBytes();
        fsw::MapZoom zoom(true);
        CHECK(zoom.Init(pak));
        CHECK(loaded() == 3);
        auto* servo = static_cast<MMI::AudioSample*>(MMI::GetBOLTMember(MMI::mmivideo_Ptr, 0x20005));
        for (int i = 0; i < 34; ++i) zoom.Advance(.02f);
        CHECK(zoom.Stage() == 1 && servo && !MMI::IsSamplePlaying(servo, false));
        zoom.Advance(.02f);
        CHECK(servo && MMI::IsSamplePlaying(servo, false) == 1);
        for (int i = 0; i < 400 && !zoom.DoneZooming(); ++i) zoom.Advance(.02f);
        zoom.Advance(.02f);
        CHECK(zoom.HoldingMap() && loaded() == 3);
        zoom.SetDoneLoading();
        zoom.Advance(.02f);
        CHECK(zoom.Stage() == 20 && loaded() == 0);
        for (int i = 0; i < 90 && zoom.Stage() < 22; ++i) zoom.Advance(.02f);
        CHECK(zoom.Stage() == 22 && fsw::render::Textures().residentBytes() > baseline);
        zoom.Advance(.02f);  // Exit runs on entry to stage 22, before mission teardown.
        CHECK(fsw::render::Textures().residentBytes() == baseline);
    }
    CHECK(MMI::LoadedSampleBytes() == 0);
    MMI::CloseBOLTLib(&MMI::mmivideo_Ptr);
}

static int Data() {
    const char* inst = std::getenv("FSW_TEST_INSTALL");
    if (!inst || !*inst) {
        std::puts("pak_tests --data: FSW_TEST_INSTALL not set, skipped");
        return 77;
    }
    MMI::SetBOLTPath(inst);
    const std::vector<std::string> paks = fsw::ListFSWPaks();
    CHECK(paks.size() == 16);
    fsw::gs::LocalMemory gs;
    int total = 0, failed = 0, maps = 0;
    for (const std::string& name : paks) {
        fsw::PakView pak;
        if (!pak.Load(fsw::ReadFSWFile(name.c_str()))) {
            std::fprintf(stderr, "  %s: %s\n", name.c_str(), pak.Error().c_str());
            ++failed;
            continue;
        }
        fsw::MapZoomData map;
        if (fsw::DecodeMapZoom(pak.MapZoomBlock(), map)) {
            ++maps;
            if (maps == 1) ZoomAudio(pak);
            for (const auto& image : map.images) CHECK(!image.levels.empty());
            CHECK(!fsw::DecodeMapZoom(pak.MapZoomBlock().first(0x810), map));
        }
        for (int i = 0; i < pak.TextureCount(); ++i) {
            const MMI::CreatedTexture c = MMI::CreatePS2Texture(pak.Texture(i), pak.TextureBlock(), pak.TextureBlockSize());
            const MMI::DecodedTexture d = c.error.empty() ? MMI::DecodeTexture(c.tex, gs) : MMI::DecodedTexture{{}, c.error};
            if (!d.error.empty() || d.levels.size() != size_t(c.tex.mips ? c.tex.mips : 1)) {
                std::fprintf(stderr, "  %s #%d: %s\n", name.c_str(), i, d.error.c_str());
                ++failed;
            }
            ++total;
        }
    }
    std::printf("pak_tests --data: %zu paks, %d textures, %d failed\n", paks.size(), total, failed);
    CHECK(maps == 15);
    CHECK(total == 6784 && failed == 0);

    fsw::PakView shell;
    CHECK(shell.Load(fsw::ReadFSWFile("Shell.pak")));
    CHECK(shell.TextureCount() == 169 && shell.FontCount() == 4);
    CHECK(shell.SurfaceTexture(shell.FindSurface("SHELL_BACKGROUND.tga")) == 30);
    const char* fonts[] = {"Lucida10.tga", "ocraext10.tga", "ocraext12.tga", "ocraext14.tga"};
    for (int i = 0; i < 4; ++i) {
        Font f;
        CHECK(f.FromRecord(shell.Font(i), Font::kRecordSize));
        CHECK(f.textureName() == fonts[i]);
        CHECK(shell.FindSurface(f.textureName().c_str()) >= 0);
        CHECK(f.Width("English", 7) > 0 && f.glyph('A').ch == 'A');
    }
    // ocraext12: 'A' advances 10, quad (1, 4)..(8, 15); its texture is 256 x 128 (Font::Init's half texel is runtime
    // state, 0 in the pak)
    Font o12;
    o12.FromRecord(shell.Font(2), Font::kRecordSize);
    CHECK(o12.glyph('A').x0 == 1 && o12.glyph('A').y0 == 4 && o12.glyph('A').x1 == 8 && o12.glyph('A').y1 == 15);
    const MMI::PakTexture t12 = shell.Texture(shell.SurfaceTexture(shell.FindSurface("ocraext12.tga")));
    CHECK(t12.Log2Width() == 8 && t12.Log2Height() == 7);
    o12.Init(1 << t12.Log2Width(), 1 << t12.Log2Height());
    CHECK(o12.halfTexelU() == 0.5f / 255.0f && o12.halfTexelV() == 0.5f / 127.0f);
    const uint8_t* csv = nullptr;
    size_t size = 0;
    CHECK(shell.FindMemFile("LOCMENU.CSV", &csv, &size) && size == 0x6d6);
    CHECK(shell.FindMemFile("CONTROLTEMPLATE.CSV", &csv, &size));
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--data") == 0) {
        const int r = Data();
        if (r == 77) return 77;
        if (g_failures == 0) std::puts("pak_tests --data: ok");
        return g_failures;
    }
    Synthetic();
    if (g_failures == 0) std::puts("pak_tests: ok");
    return g_failures;
}
