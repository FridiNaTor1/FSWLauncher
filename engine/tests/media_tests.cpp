// Tests for the media code (engine/media, engine/interface): IPU IDEC + CSC on hand-made bit streams, IPU stream
// containers and the play scheduling on a synthetic archive, SPU ADPCM / VAG headers / stream info, PSS demuxing and
// audio, the name CRCs and the LNG string table. `media_tests --data` decodes every IPU frame and audio member of
// BOLT/MMIVIDEF.BLT, every PSS (audio, and video when the build has an MPEG-2 backend) and checks the five LNG files
// of the install in FSW_TEST_INSTALL (exit 77 = skipped when it is not set).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "bolt/bolt.h"
#include "bolt/mmifile.h"
#include "bolt_test_util.h"
#include "interface/crc.h"
#include "interface/location_table.h"
#include "media/ipu.h"
#include "media/ipustream.h"
#include "media/mpeg2video.h"
#include "media/pss.h"
#include "media/vag.h"
#include "media/yuv_fast.h"

namespace fs = std::filesystem;
static int g_failures = 0;
static int g_checks = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++g_checks;                                                                    \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            ++g_failures;                                                              \
        }                                                                              \
    } while (0)

// MSB-first bit writer.
struct BitW {
    std::vector<uint8_t> d;
    size_t bits = 0;
    void put(uint32_t v, int n) {
        for (int i = n - 1; i >= 0; --i) {
            if (bits % 8 == 0) d.push_back(0);
            if (v >> i & 1) d.back() |= uint8_t(0x80 >> (bits % 8));
            ++bits;
        }
    }
    void str(const char* s) {
        for (; *s; ++s) put(*s == '1', 1);
    }
};

static const char* kDcLumaCode[] = {"100", "00", "01", "101", "110", "1110", "11110", "111110", "1111110"};
static const char* kDcChromaCode[] = {"00", "01", "10", "110", "1110", "11110", "111110", "1111110", "11111110"};

static void putDc(BitW& w, int diff, bool luma) {
    int size = 0;
    for (int a = std::abs(diff); a; a >>= 1) ++size;
    w.str((luma ? kDcLumaCode : kDcChromaCode)[size]);
    if (size) w.put(uint32_t(diff < 0 ? diff + (1 << size) - 1 : diff), size);
}

// The reference conversion (the formula in ipu.cpp).
static uint8_t cscR(int y, int cr) {
    const double v = 1.164 * (y < 16 ? 0 : y - 16) + 1.596 * (cr - 128);
    return uint8_t(std::clamp(int(std::lround(v)), 0, 255));
}

// One macroblock of flat blocks: Y quadrants y[4], Cb, Cr; DC prediction from `pred` (updated).
static void putFlatMb(BitW& w, const int y[4], int cb, int cr, int pred[3]) {
    for (int b = 0; b < 4; ++b) {
        putDc(w, y[b] - pred[0], true);
        pred[0] = y[b];
        w.str("10");  // EOB
    }
    putDc(w, cb - pred[1], false);
    pred[1] = cb;
    w.str("10");
    putDc(w, cr - pred[2], false);
    pred[2] = cr;
    w.str("10");
}

static void testIpuTables() {
    CHECK(MMI::IpuTablesSelfCheck() == 0);
    // the default intra matrix sceIpuInit loads (scan order) is the MPEG default matrix (raster) in zig-zag order
    static const uint8_t raster[64] = {8,  16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37,
                                       19, 22, 26, 27, 29, 34, 34, 38, 22, 22, 26, 27, 29, 34, 37, 40,
                                       22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32, 35, 40, 48, 58,
                                       26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83};
    bool ok = true;
    for (int i = 0; i < 64; ++i) ok = ok && MMI::kIpuDefaultIntraMatrix[i] == raster[MMI::kIpuZigzag[i]];
    CHECK(ok);
    std::vector<int> z(64, 0), a(64, 0);
    for (int i = 0; i < 64; ++i) z[MMI::kIpuZigzag[i]]++, a[MMI::kIpuAlternate[i]]++;
    CHECK(std::count(z.begin(), z.end(), 1) == 64 && std::count(a.begin(), a.end(), 1) == 64);
}

static void testIdecFlat() {
    // one 16x16 frame: header byte 0, macroblock type "1" (intra), DC-only blocks
    BitW w;
    w.put(0, 8);
    w.str("1");
    int pred[3] = {128, 128, 128};
    const int y[4] = {128, 64, 192, 100};
    putFlatMb(w, y, 128, 140, pred);
    w.put(0, 32);  // start code prefix: the end
    std::vector<uint8_t> out(16 * 16 * 4), mb(16 * 16 * 4);
    MMI::IpuCore ipu;
    CHECK(MMI::DecodeIPUFrame(ipu, w.d.data(), w.d.size(), 16, 16, true, out.data(), mb.data()));
    CHECK(out == mb);  // one macroblock: raster = macroblock order
    for (int q = 0; q < 4; ++q) {
        const int px = (q & 1) * 8 + 3, py = (q >> 1) * 8 + 5;
        const uint8_t* p = &out[(py * 16 + px) * 4];
        CHECK(p[0] == cscR(y[q], 140));
        CHECK(p[3] == 0x80);
    }
    // RGB16 output: dithered 5-bit channels, alpha bit set (thresholds 0)
    std::vector<uint8_t> o16(16 * 16 * 2);
    CHECK(MMI::DecodeIPUFrame(ipu, w.d.data(), w.d.size(), 16, 16, false, o16.data()));
    const uint16_t v = uint16_t(o16[0] | o16[1] << 8);
    CHECK((v & 0x8000) != 0);
    CHECK(std::abs(int(v & 31) * 8 - cscR(128, 140)) <= 8);
    // a frame with fewer macroblocks than the picture fails
    CHECK(!MMI::DecodeIPUFrame(ipu, w.d.data(), w.d.size(), 32, 16, true, std::vector<uint8_t>(32 * 16 * 4).data()));
}

static void testMacroblockOrder() {
    // Six distinct macroblocks in a non-square picture. Compare direct
    // row writes with the separate macroblock-order reference.
    BitW w;
    w.put(0, 8);
    int pred[3] = {128, 128, 128};
    for (int i = 0; i < 6; ++i) {
        if (i) w.str("1");
        w.str("1");
        const int y[4] = {20 + i * 20, 67, 90, 171};
        putFlatMb(w, y, 90 + i, 150 - i, pred);
    }
    w.put(0, 32);
    MMI::IpuCore ipu;
    for (bool rgba : {false, true}) {
        for (bool columns : {false, true}) {
            std::vector<uint8_t> direct(48 * 32 * (rgba ? 4 : 2)), reference(direct.size()), blocks(direct.size());
            CHECK(MMI::DecodeIPUFrame(ipu, w.d.data(), w.d.size(), 48, 32, rgba, direct.data(), nullptr, columns));
            CHECK(MMI::DecodeIPUFrame(ipu, w.d.data(), w.d.size(), 48, 32, rgba, reference.data(), blocks.data(), columns));
            CHECK(direct == reference);
        }
    }
    // 32x32, 4 macroblocks of RGB16 filled with their index: row by row, or down the columns (header flags bit 0)
    std::vector<uint8_t> mbs(4 * 512), out(32 * 32 * 2);
    for (int i = 0; i < 4; ++i) std::fill(mbs.begin() + i * 512, mbs.begin() + (i + 1) * 512, uint8_t(i));
    MMI::IpuMacroblocksToRaster(mbs.data(), 32, 32, 2, out.data(), false);
    CHECK(out[(0 * 32 + 20) * 2] == 1 && out[(20 * 32 + 0) * 2] == 2 && out[(31 * 32 + 31) * 2] == 3);
    MMI::IpuMacroblocksToRaster(mbs.data(), 32, 32, 2, out.data(), true);
    CHECK(out[(0 * 32 + 20) * 2] == 2 && out[(20 * 32 + 0) * 2] == 1 && out[(31 * 32 + 31) * 2] == 3);
}

static void testIdecQuantEscape() {
    // two macroblocks; the second changes the quantiser (type "01", code 5) and has one escaped AC coefficient
    BitW w;
    w.put(0, 8);
    int pred[3] = {128, 128, 128};
    w.str("1");
    const int flat[4] = {100, 100, 100, 100};
    putFlatMb(w, flat, 128, 128, pred);
    w.str("1");       // macroblock_address_increment 1
    w.str("01");      // intra + quant
    w.put(5, 5);      // quantiser_scale_code 5 -> scale 10
    putDc(w, 120 - pred[0], true);
    pred[0] = 120;
    w.str("000001");  // escape
    w.put(0, 6);      // run 0
    w.put(16, 12);    // level 16
    w.str("10");
    for (int b = 1; b < 4; ++b) {
        putDc(w, 0, true);
        w.str("10");
    }
    putDc(w, 0, false);
    w.str("10");
    putDc(w, 0, false);
    w.str("10");
    w.put(0, 32);
    MMI::IpuCore ipu;
    MMI::IpuBits bits(w.d.data(), w.d.size());
    bits.Skip(8);
    std::vector<uint8_t> out(3 * 1024), yuv(3 * 384);
    ipu.yuvSink = yuv.data();
    MMI::IpuIdecCmd cmd;
    CHECK(ipu.Idec(bits, MMI::IpuCtrl{}, cmd, out.data(), 3) == 2);  // stops at the start code
    CHECK(yuv[0] == 100);
    // block 0 of macroblock 1: F[0][0] = 120 * 8, F[0][1] = 2 * 16 * W(16) * 10 / 32 = 160, mismatch control off
    // (sum odd? 960 + 160 = 1120 even -> F[7][7] = 1). Reference IDCT:
    double F[64] = {};
    F[0] = 960;
    F[1] = 160;
    F[63] = 1;
    bool ok = true;
    for (int yy = 0; yy < 8; ++yy)
        for (int xx = 0; xx < 8; ++xx) {
            double s = 0;
            for (int v = 0; v < 8; ++v)
                for (int u = 0; u < 8; ++u) {
                    const double cu = u ? 1 : std::sqrt(0.5), cv = v ? 1 : std::sqrt(0.5);
                    s += cu * cv / 4 * F[v * 8 + u] * std::cos((2 * xx + 1) * u * M_PI / 16) *
                         std::cos((2 * yy + 1) * v * M_PI / 16);
                }
            const int ref = std::clamp(int(std::floor(s + 0.5)), 0, 255);
            ok = ok && yuv[384 + yy * 16 + xx] == ref;
        }
    CHECK(ok);
    // an invalid macroblock type ("00") is an error
    BitW bad;
    bad.str("00");
    bad.put(0xffff, 16);
    MMI::IpuBits bb(bad.d.data(), bad.d.size());
    CHECK(ipu.Idec(bb, MMI::IpuCtrl{}, cmd, out.data(), 1) == -1);
}

// A synthetic IPU stream member: n frames of one macroblock each, frame k a flat grey 16 + 10k.
static std::vector<uint8_t> makeIpuMember(int n, float fps) {
    std::vector<std::vector<uint8_t>> frames;
    for (int k = 0; k < n; ++k) {
        BitW w;
        w.put(0, 8);
        w.str("1");
        int pred[3] = {128, 128, 128};
        const int y[4] = {16 + 10 * k, 16 + 10 * k, 16 + 10 * k, 16 + 10 * k};
        putFlatMb(w, y, 128, 128, pred);
        w.put(0x000001b0, 32);
        frames.push_back(w.d);
    }
    const uint32_t dataOff = uint32_t((0x20 + 8 * n + 15) & ~15);
    std::vector<uint8_t> m(dataOff, 0);
    std::memcpy(m.data(), "BIPU", 4);
    bolttest::put32(m, 4, 1);
    bolttest::put32(m, 0xc, dataOff);
    bolttest::put16(m, 0x14, 16);
    bolttest::put16(m, 0x16, 16);
    bolttest::put32(m, 0x18, uint32_t(n));
    uint32_t f;
    std::memcpy(&f, &fps, 4);
    bolttest::put32(m, 0x1c, f);
    for (int k = 0; k < n; ++k) {
        const uint32_t off = uint32_t(m.size() - dataOff);
        bolttest::put32(m, 0x20 + 8 * size_t(k), off);
        bolttest::put32(m, 0x24 + 8 * size_t(k), uint32_t(frames[k].size()));
        m.insert(m.end(), frames[k].begin(), frames[k].end());
        m.resize((m.size() + 15) & ~size_t(15), 0);
    }
    bolttest::put32(m, 0x10, uint32_t(m.size() - dataOff));
    return m;
}

static std::vector<uint8_t> makeVagHeader(const char* magic, uint32_t il, uint32_t size, uint32_t rate) {
    std::vector<uint8_t> h(0x30, 0);
    std::memcpy(h.data(), magic, 4);
    bolttest::put32(h, 8, il);
    for (int i = 0; i < 4; ++i) h[0x0c + i] = uint8_t(size >> (24 - 8 * i)), h[0x10 + i] = uint8_t(rate >> (24 - 8 * i));
    std::memcpy(h.data() + 0x20, "test", 4);
    return h;
}

static void testIpuStreamAndAudio(const fs::path& dir) {
    using bolttest::Member;
    std::vector<std::vector<Member>> groups(1);
    groups[0].push_back({0x28, MMI::BOLT_IPUStream, makeIpuMember(10, 25.0f), 0});
    // a VAGi stream: 0x800 header area, 3 full block pairs of 0x2000 + a last pair (left padded, right 0x1000)
    std::vector<uint8_t> vagi = makeVagHeader("VAGi", 0x2000, 3 * 0x2000 + 0x1000, 24000);
    vagi.resize(0x800, 0);
    for (int k = 0; k < 8; ++k) {
        std::vector<uint8_t> blk(0x2000, 0);
        for (size_t b = 0; b < blk.size(); b += 16) {
            blk[b] = 0x0c;                       // shift 12, filter 0
            for (int i = 2; i < 16; ++i) blk[b + i] = uint8_t(k & 1 ? 0xff : 0x11);  // right -1, left +1
        }
        if (k == 7) blk.resize(0x1000);
        vagi.insert(vagi.end(), blk.begin(), blk.end());
    }
    groups[0].push_back({0xa8, MMI::BOLT_AudioStream, vagi, 0});
    // a VAGp sample: silent lead block, two blocks, the second with the loop-end flag, then one more
    std::vector<uint8_t> vagp = makeVagHeader("VAGp", 0, 16 * 4, 12000);
    vagp.resize(0x30 + 16, 0);
    for (int k = 0; k < 3; ++k) {
        std::vector<uint8_t> blk(16, 0x22);
        blk[0] = 0x0c;
        blk[1] = k == 1 ? 1 : 0;
        vagp.insert(vagp.end(), blk.begin(), blk.end());
    }
    groups[0].push_back({0x08, MMI::BOLT_AudioSample, vagp, 0});
    groups[0].push_back({0xa8, MMI::BOLT_AudioStream, vagp, 0});
    groups[0].push_back({0x08, MMI::BOLT_AudioSample, vagi, 0});
    auto invalid = vagp;
    invalid[0x3f] = 1;
    groups[0].push_back({0x08, MMI::BOLT_AudioSample, invalid, 0});
    invalid = vagp;
    std::fill(invalid.begin() + 0x40, invalid.begin() + 0x50, 0);
    groups[0].push_back({0x08, MMI::BOLT_AudioSample, invalid, 0});
    invalid[3] = 's';
    groups[0].push_back({0x08, MMI::BOLT_AudioSample, invalid, 0});
    invalid[0x4f] = 1;
    invalid.resize(0xa0, 0);
    groups[0].push_back({0x08, MMI::BOLT_AudioSample, invalid, 0});
    const fs::path arc = dir / "ipu.blt";
    CHECK(bolttest::writeFile(arc, bolttest::buildArchive(groups)));
    MMI::BOLTLib* lib = nullptr;
    CHECK(MMI::OpenBOLTLib(&lib, MMI::DefaultBOLTProcs(), arc.string()));
    if (!lib) return;

    // --- IPU stream
    {
        MMI::IPUSTREAM s(1);
        CHECK(s.Open(lib, MMI::BOLTId(0, 0)));
        CHECK(s.Width() == 16 && s.Height() == 16 && s.NumFrames() == 10 && s.CurrentFrame() == -1);
        CHECK(s.Pixels()[0] == 0x80);  // SetupNewTexture fills with 0x80
        // 25 fps, 0.02 s per call; the end (rangeEnd) is reported after the last frame
        std::vector<int> got;
        bool pixelsOk = true;
        for (int call = 0; call < 24; ++call) {
            CHECK(s.IsReady());
            const int f = s.Play(0.02f);
            got.push_back(f);
            if (f >= 0 && f < 10) pixelsOk = pixelsOk && s.Pixels()[0] == cscR(16 + 10 * f, 128);
        }
        CHECK(pixelsOk);
        // the accumulated time reaches 1/25 s on every second call: 0 1 1 2 2 ..
        CHECK(got[0] == 0 && got[1] == 1 && got[2] == 1 && got[3] == 2 && got[4] == 2);
        bool mono = true;
        for (size_t i = 1; i < got.size(); ++i) mono = mono && got[i] >= got[i - 1];
        CHECK(mono);
        CHECK(got.back() == 10);  // rangeEnd once a non-looping movie has ended
        CHECK(!s.Failed());
        // looping: frames come back to 0
        MMI::IPUSTREAM l(1);
        CHECK(l.Open(lib, MMI::BOLTId(0, 0)));
        l.SetLoop(true);
        l.DecodeAhead();
        int wraps = 0, prev = -1;
        for (int call = 0; call < 50; ++call) {
            const int f = l.Play(0.02f);
            CHECK(l.Pixels()[0] == cscR(16 + 10 * f, 128));
            if (f < prev) ++wraps;
            prev = f;
        }
        CHECK(wraps == 2);
        // Neither a jump past the predicted pair nor a range change
        // may publish an old frame. Compare the entire loop to serial.
        MMI::IPUSTREAM serial(1);
        CHECK(serial.Open(lib, MMI::BOLTId(0, 0)));
        serial.SetLoop(true);
        CHECK(l.SetPlayRange(2, 5) && serial.SetPlayRange(2, 5));
        CHECK(l.JumpToFrame(3) == 3 && serial.JumpToFrame(3) == 3);
        for (float dt : {0.0f, .02f, .04f, .12f, .06f, .02f, .02f}) {
            CHECK(l.Play(dt) == serial.Play(dt));
            CHECK(std::memcmp(l.Pixels(), serial.Pixels(), 16 * 16 * 4) == 0);
        }
        CHECK(l.Close());
        // An external decoder must receive exactly the same targets. Its
        // destination belongs to the stream even after a loop or a jump.
        CHECK(l.Open(lib, MMI::BOLTId(0, 0)));
        l.SetLoop(true);
        int decoded = -1;
        CHECK(l.SetFrameDecoder([&](int frame, uint8_t* out) {
            decoded = frame;
            out[0] = uint8_t(frame);
            return true;
        }));
        l.DecodeAhead();
        CHECK(l.SetPlayRange(2, 5) && serial.SetPlayRange(2, 5));
        CHECK(l.JumpToFrame(3) == 3 && serial.JumpToFrame(3) == 3);
        for (int tick = 0; tick < 50; ++tick) {
            const int target = serial.Play(.02f);
            CHECK(l.Play(.02f) == target && decoded == target && l.Pixels()[0] == target);
        }
        CHECK(l.Close());
        // A short read can leave a partial picture. Release the cache
        // and replace the entire frame before the first presentation.
        CHECK(l.Open(lib, MMI::BOLTId(0, 0)));
        int attempts = 0;
        CHECK(l.SetFrameDecoder([&](int, uint8_t* out) {
            ++attempts;
            std::memset(out, 0xff, 16 * 16 * 4);
            return false;
        }));
        for (int i = 0; i < 8; ++i) {
            const int f = l.Play(.02f);
            CHECK(!l.Failed() && attempts == 1 && l.Pixels()[0] == cscR(16 + 10 * f, 128));
        }
        // A decoder of 4:2:0 planes: the stream hands them out as they are. When it fails, the archive's own
        // picture comes back, as pixels again.
        MMI::IPUSTREAM yuv(1);
        CHECK(yuv.Open(lib, MMI::BOLTId(0, 0)) && !yuv.Planar());
        int last = 100;
        CHECK(yuv.SetPlaneDecoder([&](int frame, uint8_t* out) {
            std::memset(out, 0x40 + frame, 16 * 16 * 3 / 2);
            return frame <= last;
        }));
        for (int i = 0; i < 4; ++i) {
            const int f = yuv.Play(.02f);
            CHECK(yuv.Planar() && yuv.Pixels()[0] == 0x40 + f && yuv.Pixels()[16 * 16 * 3 / 2 - 1] == 0x40 + f);
        }
        last = yuv.CurrentFrame();
        for (int i = 0; i < 4; ++i) {
            const int f = yuv.Play(.04f);
            CHECK(f > last && !yuv.Failed() && !yuv.Planar());
            CHECK(yuv.Pixels()[0] == cscR(16 + 10 * f, 128) && yuv.Pixels()[16 * 16 * 4 - 1] == 0x80);
        }
        // play range + jump
        MMI::IPUSTREAM r(1);
        CHECK(r.Open(lib, MMI::BOLTId(0, 0)));
        r.DecodeAhead();
        CHECK(r.SetPlayRange(4, 3));
        CHECK(r.Play(0.02f) == 4);
        CHECK(r.JumpToFrame(6) == 6);
        CHECK(r.Play(0.02f) == 6);
        CHECK(r.Pixels()[0] == cscR(76, 128));
        // RGB16 frames
        MMI::IPUSTREAM h(0);
        CHECK(h.Open(lib, MMI::BOLTId(0, 0)) && h.BytesPerPixel() == 2);
        h.DecodeAhead();
        CHECK(h.Play(0.02f) == 0 && (h.Pixels()[1] & 0x80));
        // a member of another type is refused
        CHECK(!h.Open(lib, MMI::BOLTId(0, 1)));
    }
    // --- audio
    {
        MMI::AudioSampleInfo a;
        CHECK(MMI::ReadMemberVagInfo(lib, MMI::BOLTId(0, 1), &a));
        CHECK(a.magic == "VAGi" && a.rate == 24000 && a.interleave == 0x2000 && a.size == 2 * (3 * 0x2000 + 0x1000));
        CHECK(a.flags == (MMI::kAudioStream | MMI::kAudioStereo) && a.name == "test");
        MMI::AudioSampleInfo s;
        CHECK(MMI::CreateAudioStreamInfoForBOLTMember(lib, MMI::BOLTId(0, 1), 24000, 4, &s));
        CHECK(s.size == a.size && s.interleave == 0x2000 && s.dataOffset == a.dataOffset);
        std::vector<int16_t> pcm;
        int ch = 0;
        CHECK(MMI::DecodeAudioSample(lib, s, &pcm, &ch) && ch == 2);
        CHECK(pcm.size() == size_t((3 * 0x2000 + 0x1000) / 16 * 28 * 2));
        bool lr = true;
        for (size_t i = 0; i < pcm.size(); i += 2) lr = lr && pcm[i] == 1 && pcm[i + 1] == -1;
        CHECK(lr);
        // VAGp sample: stops after the loop-end block
        MMI::AudioSampleInfo p;
        CHECK(MMI::ReadMemberVagInfo(lib, MMI::BOLTId(0, 2), &p));
        CHECK(p.magic == "VAGp" && p.rate == 12000 && p.size == 16 * 3 && p.flags == 0);
        CHECK(MMI::DecodeAudioSample(lib, p, &pcm, &ch) && ch == 1 && pcm.size() == 56 && pcm[0] == 2);
        // ReadCurMemberVAGheader 0x3e8520 checks the loader mode, then
        // the entire silent lead block and first encoded block for effects.
        for (int i = 3; i <= 7; ++i) CHECK(!MMI::ReadMemberVagInfo(lib, MMI::BOLTId(0, i), &a));
        CHECK(MMI::ReadMemberVagInfo(lib, MMI::BOLTId(0, 8), &a));
        CHECK(a.flags == MMI::kAudioStereo && a.size == 96);
        // headers the game refuses
        auto bad = makeVagHeader("VAGi", 0x1000, 0x1000, 24000);
        CHECK(!MMI::ParseVagHeader(bad.data(), 0, 0x8000, &a));
        bad = makeVagHeader("RIFF", 0, 0, 0);
        CHECK(!MMI::ParseVagHeader(bad.data(), 0, 0x8000, &a));
    }
    MMI::CloseBOLTLib(&lib);
}

static void testAdpcm() {
    MMI::SpuAdpcm d;
    uint8_t blk[16] = {0x0c, 0};
    blk[2] = 0xf1;  // samples 1, -1
    int16_t s[28];
    CHECK(d.DecodeBlock(blk, s) == 0 && s[0] == 1 && s[1] == -1 && s[2] == 0);
    MMI::SpuAdpcm f;
    f.s1 = 64;
    uint8_t b2[16] = {0x1c, 7};  // filter 1: + s1 * 60 / 64
    CHECK(f.DecodeBlock(b2, s) == 7 && s[0] == 60);
    // shift 0: the nibble in the top bits; saturation
    MMI::SpuAdpcm g;
    uint8_t b3[16] = {0x40, 0, 0x77};
    g.s1 = 32767;
    g.s2 = 0;
    g.DecodeBlock(b3, s);
    CHECK(s[0] == 32767);
}

static std::vector<uint8_t> pesPacket(uint8_t id, const std::vector<uint8_t>& payload, int64_t pts) {
    std::vector<uint8_t> p = {0, 0, 1, id, 0, 0, 0x81, uint8_t(pts >= 0 ? 0x80 : 0), uint8_t(pts >= 0 ? 5 : 0)};
    if (pts >= 0)
        p.insert(p.end(), {uint8_t(0x21 | (pts >> 29 & 0x0e)), uint8_t(pts >> 22), uint8_t(pts >> 14 | 1),
                           uint8_t(pts >> 7), uint8_t(pts << 1 | 1)});
    p.insert(p.end(), payload.begin(), payload.end());
    const size_t len = p.size() - 6;
    p[4] = uint8_t(len >> 8);
    p[5] = uint8_t(len);
    return p;
}

static void testPss(const fs::path& dir) {
    std::vector<uint8_t> ps = {0, 0, 1, 0xba, 0x44, 0, 4, 0, 4, 1, 0, 0, 3, 0xf8};  // MPEG-2 pack header
    ps.insert(ps.end(), {0, 0, 1, 0xbb, 0, 2, 0, 0});                            // system header
    std::vector<uint8_t> es = {0, 0, 1, 0xb3, 1, 2, 3, 4, 0, 0, 1, 0, 8, 0, 0};
    auto v = pesPacket(0xe0, es, 9000);
    ps.insert(ps.end(), v.begin(), v.end());
    // audio: SShd (ADPCM, 48000 Hz, 2 channels, interleave 16), SSbd 64 bytes = 2 rounds
    std::vector<uint8_t> a = {0xff, 0xa0, 0, 0};
    std::vector<uint8_t> hdr(8 + 0x18 + 8, 0);
    std::memcpy(hdr.data(), "SShd", 4);
    bolttest::put32(hdr, 4, 0x18);
    bolttest::put32(hdr, 8, 0x10);
    bolttest::put32(hdr, 12, 48000);
    bolttest::put32(hdr, 16, 2);
    bolttest::put32(hdr, 20, 16);
    bolttest::put32(hdr, 24, 0xffffffffu);
    bolttest::put32(hdr, 28, 0xffffffffu);
    std::memcpy(hdr.data() + 32, "SSbd", 4);
    bolttest::put32(hdr, 36, 64);
    a.insert(a.end(), hdr.begin(), hdr.end());
    for (int r = 0; r < 2; ++r)
        for (int c = 0; c < 2; ++c) {
            uint8_t blk[16] = {0x0c, 0};
            for (int i = 2; i < 16; ++i) blk[i] = c ? 0x22 : 0x11;
            a.insert(a.end(), blk, blk + 16);
        }
    // split the audio over two packets (the second without the SShd), with a padding packet between
    std::vector<uint8_t> a1(a.begin(), a.begin() + 40), a2 = {0xff, 0xa0, 0, 0};
    a2.insert(a2.end(), a.begin() + 40, a.end());
    auto p1 = pesPacket(0xbd, a1, 3000);
    ps.insert(ps.end(), p1.begin(), p1.end());
    ps.insert(ps.end(), {0, 0, 1, 0xbe, 0, 3, 0xff, 0xff, 0xff});
    auto p2 = pesPacket(0xbd, a2, -1);
    ps.insert(ps.end(), p2.begin(), p2.end());
    auto v2 = pesPacket(0xe0, {1, 0, 7}, -1);
    ps.insert(ps.end(), v2.begin(), v2.end());
    ps.insert(ps.end(), {0, 0, 1, 0xb9});
    const fs::path f = dir / "T.PSS";
    CHECK(bolttest::writeFile(f, ps));
    MMI::PssMovie m;
    CHECK(m.Open(f));
    CHECK(m.PictureCount() == 2);
    uint32_t rate = 0, scale = 0;  // (frame_rate_code 4 in the test's sequence header)
    CHECK(m.FrameRate(&rate, &scale) && rate == 30000 && scale == 1001 && std::fabs(m.FrameRate() - 29.97) < 0.01);
    CHECK(m.VideoBytes() == es.size() + 3 && m.VideoPackets() == 2);
    CHECK(std::fabs(m.FirstVideoPts() - 0.1) < 1e-9 && m.AudioPackets() == 2);
    const auto& h = m.Audio();
    CHECK(h.present && h.type == 0x10 && h.rate == 48000 && h.channels == 2 && h.interleave == 16 && h.dataSize == 64);
    std::vector<int16_t> pcm;
    CHECK(m.DecodeAudio(&pcm) && pcm.size() == 2 * 28 * 2);
    bool ok = true;
    for (size_t i = 0; i < pcm.size(); i += 2) ok = ok && pcm[i] == 1 && pcm[i + 1] == 2;
    CHECK(ok);
    // a packet running past the end of the data is an error, not an end
    MMI::PssDemuxer dm;
    CHECK(dm.Open(std::vector<uint8_t>{0, 0, 1, 0xe0, 0, 50, 1}));
    MMI::PssPacket pk;
    CHECK(!dm.Next(&pk) && dm.Error());
}

static void testCrcAndTable() {
    CHECK(CalcCRC("123456789", 9) == 0xFC891918u);  // CRC-32/BZIP2 check value
    CHECK(CalcLowerCRC(static_cast<const void*>("ABC"), size_t(3)) == CalcCRC("abc", 3));
    CHECK(CalcStrCRC("Menu.Shell") == CalcCRC("menu.shell", 10));
    CHECK(CalcLowerCRC("") == 0 && CalcLowerCRC("", 7) == 7);
    const uint32_t k = CalcStrCRC("FSW1.Stream");
    CHECK(InvertCRC(k) && std::string(InvertCRC(k)) == "FSW1.Stream");
    const uint32_t s = CalcStrCRC("Speech::Alpha_01");
    CHECK(InvertCRC(s) && std::string(InvertCRC(s)) == "Speech::");
    CHECK(InvertCRC(0x12345678u) == nullptr || CalcStrCRC(InvertCRC(0x12345678u)) == 0x12345678u);

    // a table with 3 entries, the last one outside the searched count
    const char16_t* strs[] = {u"Hello", u"Wélt", u"hidden"};
    std::vector<uint8_t> t(12 + 3 * 8, 0);
    std::vector<uint8_t> sb = {0, 0};  // offset 0: empty string
    uint32_t keys[3] = {CalcStrCRC("a.one"), CalcStrCRC("a.two"), 0};
    if (keys[0] > keys[1]) std::swap(keys[0], keys[1]), std::swap(strs[0], strs[1]);
    keys[2] = 0xffffffffu;
    for (int i = 0; i < 3; ++i) {
        bolttest::put32(t, 12 + 8 * size_t(i), keys[i]);
        bolttest::put32(t, 16 + 8 * size_t(i), uint32_t(sb.size()));
        for (const char16_t* p = strs[i];; ++p) {
            sb.push_back(uint8_t(*p));
            sb.push_back(uint8_t(*p >> 8));
            if (!*p) break;
        }
    }
    bolttest::put32(t, 0, 3);
    bolttest::put32(t, 4, 2);
    bolttest::put32(t, 8, uint32_t(sb.size()));
    t.insert(t.end(), sb.begin(), sb.end());
    CLocationStringTable tab;
    CHECK(std::u16string(tab.Find(keys[0])) == u"#UNINITIALIZED");
    CHECK(tab.SetupWithData(t.data(), uint32_t(t.size())));
    CHECK(!tab.SetupWithData(t.data(), uint32_t(t.size())));  // already set up
    bool found = false;
    CHECK(std::u16string(tab.Find(keys[0], &found)) == strs[0] && found);
    CHECK(std::u16string(tab.Find(keys[1])) == strs[1]);
    CHECK(std::u16string(tab.Find(keys[2], &found)).empty() && !found);  // beyond the searched entries
    CHECK(std::u16string(tab.Find(0x1234, &found)).empty() && !found);
    CHECK(LocationToUtf8(u"Wé") == "W\xc3\xa9");
    tab.Clear();
    CHECK(!tab.SetupWithData(t.data(), 20));  // too short for its counts
    t[4] = 4;  // searchCount > count
    CHECK(!tab.SetupWithData(t.data(), uint32_t(t.size())));
}

// ------------------------------------------------------------------------------------------------------------------
static int dataTests(bool usa) {
    const char* env = std::getenv(usa ? "FSW_TEST_PS2_USA_INSTALL" : "FSW_TEST_INSTALL");
    if (!env || !*env) {
        std::puts("media_tests: install not set, skipped");
        return 77;
    }
    MMI::SetBOLTPath(env);
    MMI::BOLTLib* lib = nullptr;
    CHECK(MMI::OpenBOLTLib(&lib, MMI::DefaultBOLTProcs(), MMI::MakePlatformFilePath(usa ? "Bolt/mmividus.blt" : "Bolt/mmividef.blt").string()));
    if (!lib) return g_failures;
    int ipuMembers = 0, audioMembers = 0;
    long frames = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (uint32_t g = 0; g < lib->groups.size(); ++g) {
        const unsigned n = MMI::GetGroupIndex(lib, MMI::BOLTId(g, 0));
        for (unsigned m = 0; m < n; ++m) {
            const uint32_t id = MMI::BOLTId(g, m);
            const MMI::BOLTMember* mem = MMI::SetupMemberInfo(lib, id);
            if (mem->entry.type == MMI::BOLT_IPUStream) {
                ++ipuMembers;
                MMI::IPUSTREAM s(1);
                CHECK(s.Open(lib, id));
                CHECK(std::memcmp(s.Header().magic, "BIPU", 4) == 0);
                std::vector<uint8_t> px(size_t(s.Width()) * s.Height() * 4);
                int bad = 0;
                for (int i = 0; i < s.NumFrames(); ++i) bad += !s.DecodeFrameTo(i, px.data());
                CHECK(bad == 0);
                if (bad) std::fprintf(stderr, "  %u:%u: %d frames failed\n", g, m, bad);
                // Exercise the PAL menu stack at the Vita tick rate through the wrap.
                // Compare every published picture with independent, synchronous decoding.
                if (!usa && s.Width() == 176 && s.Height() == 768) {
                    std::vector<uint8_t> blocks(px.size());
                    MMI::IPUSTREAM reel(1);
                    CHECK(reel.Open(lib, id));
                    reel.SetLoop(true);
                    reel.DecodeAhead();
                    int count = 0, previous = -1;
                    for (int tick = 0; tick < 3 * s.NumFrames() && count <= s.NumFrames(); ++tick) {
                        const int frame = reel.Play(1.f / 60.f);
                        if (frame == previous) continue;
                        CHECK(frame == count % s.NumFrames());
                        CHECK(s.DecodeFrameTo(frame, px.data(), blocks.data()));
                        CHECK(std::memcmp(px.data(), reel.Pixels(), px.size()) == 0);
                        previous = frame;
                        ++count;
                    }
                    CHECK(!reel.Failed() && count == s.NumFrames() + 1);
                }
                frames += s.NumFrames();
            } else if (mem->entry.type == MMI::BOLT_AudioStream || mem->entry.type == MMI::BOLT_AudioSample) {
                ++audioMembers;
                MMI::AudioSampleInfo a;
                std::vector<int16_t> pcm;
                int ch = 0;
                CHECK(MMI::ReadMemberVagInfo(lib, id, &a));
                CHECK(MMI::DecodeAudioSample(lib, a, &pcm, &ch));
                CHECK(!pcm.empty());
                if (mem->entry.type == MMI::BOLT_AudioStream) {
                    // the movie code's info (no header read) describes the same data
                    MMI::AudioSampleInfo s;
                    CHECK(MMI::CreateAudioStreamInfoForBOLTMember(lib, id, 24000, 4, &s));
                    CHECK(s.dataOffset == a.dataOffset && s.size == a.size && a.rate == 24000);
                }
            }
        }
    }
    MMI::CloseBOLTLib(&lib);
    CHECK(ipuMembers == (usa ? 10 : 9) && audioMembers == (usa ? 13 : 12));
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    // PSS: every movie demuxes; audio decodes whole; video decodes when there is a backend
    const bool video = MMI::CreateMpeg2VideoDecoder() != nullptr;
    int pss = 0;
    for (const char* f : {"THQ.PSS", "PANDEMIC.PSS", "MMI_N.PSS", "ATTRACT1.PSS", "ATTRACTF.PSS", "ATTRACTG.PSS",
                          "ATTRACTI.PSS", "ATTRACTS.PSS"}) {
        if (usa && pss == 4) break;  // Remaining attract loops are European translations.
        MMI::PssMovie m;
        CHECK(m.Open(MMI::MakePlatformFilePath((std::string("VIDEO/") + f).c_str())));
        CHECK(m.Audio().present && m.Audio().type == 0x10 && m.Audio().rate == 48000 && m.Audio().channels == 2);
        // ATTRACTG / ATTRACTI / ATTRACTS end 16 bytes short of their SSbd size (the disc's data): at most the last
        // interleave round is incomplete
        const size_t round = size_t(m.Audio().interleave) * m.Audio().channels;
        CHECK(m.AudioBytes() <= m.Audio().dataSize && m.Audio().dataSize - m.AudioBytes() < round);
        std::vector<int16_t> pcm;
        CHECK(m.DecodeAudio(&pcm) && !pcm.empty());
        if (video) {
            int64_t n = 0;
            int w = 0, h = 0;
            CHECK(m.DecodeVideo([&](int64_t, int fw, int fh, const uint8_t*) { ++n, w = fw, h = fh; }));
            CHECK(w == 640 && h == 480 && n > 100);
            // audio and video last about as long (29.97 fps; ADPCM 28 samples per 16 bytes at 48 kHz)
            const double vs = double(n) / 29.97, as = double(pcm.size()) / 2 / 48000.0;
            CHECK(std::fabs(vs - as) < 1.0);
        }
        ++pss;
    }
    std::printf("media_tests --data: %d IPU members (%ld frames, %.1f s), %d audio members, %d PSS (%s), %d checks, "
                "%d failures\n",
                ipuMembers, frames, secs, audioMembers, pss, video ? "video + audio" : "audio only, no video backend",
                g_checks, g_failures);
    return g_failures;
}

// The Vita movies' converter (yuv_fast.h) against YuvFrameToRgba for every Y, Cb, Cr, in a 512x512 picture per Y,
// and an odd band split.
static void testFastYuv() {
    const MMI::FastYuvToRgba fast;
    // pixel() (the IPU macroblock conversion) against IpuCsc for every Y, Cb, Cr
    size_t pixelDiffs = 0;
    for (int yy = 0; yy < 256; ++yy)
        for (int u = 0; u < 256; ++u)
            for (int v = 0; v < 256; ++v) {
                uint8_t r0, g0, b0, r1, g1, b1;
                MMI::IpuCsc(yy, u, v, &r0, &g0, &b0);
                fast.pixel(yy, u, v, &r1, &g1, &b1);
                pixelDiffs += r0 != r1 || g0 != g1 || b0 != b1;
            }
    CHECK(pixelDiffs == 0);
    constexpr int W = 512, H = 512;
    std::vector<uint8_t> y(W * H), cb(W * H / 4), cr(W * H / 4), a(W * H * 4), b(W * H * 4);
    for (size_t i = 0; i < cb.size(); ++i) cb[i] = uint8_t(i & 255), cr[i] = uint8_t(i >> 8);
    size_t differing = 0;
    for (int value = 0; value < 256; ++value) {
        std::fill(y.begin(), y.end(), uint8_t(value));
        const MMI::YuvFrame f{W, H, y.data(), cb.data(), cr.data(), W, W / 2};
        MMI::YuvFrameToRgba(f, a.data());
        fast.rows(f, b.data(), 0, 98);
        fast.rows(f, b.data(), 98, H);
        for (size_t i = 0; i < a.size(); ++i) differing += a[i] != b[i];
    }
    CHECK(differing == 0);
    // rows16 (the Vita's in-mission AVC movies) against the IPU's own dithered RGB16 macroblock conversion
    // (CscRgb16 with dither), every Y, Cb, Cr at every dither position
    MMI::IpuCore core;
    core.Init();
    std::vector<uint8_t> mb(512), r16(W * H * 2);
    size_t differing16 = 0;
    for (int value = 0; value < 256; ++value) {
        for (size_t i = 0; i < y.size(); ++i) y[i] = uint8_t(value + (i % W) / 64 * 37);
        const MMI::YuvFrame f{W, H, y.data(), cb.data(), cr.data(), W, W / 2};
        fast.rows16(f, r16.data(), 0, 98);
        fast.rows16(f, r16.data(), 98, H);
        for (int my = 0; my < H / 16; my += value % 4 + 1)
            for (int mx = 0; mx < W / 16; ++mx) {
                uint8_t ym[256], cbm[64], crm[64];
                for (int r = 0; r < 16; ++r) std::memcpy(ym + r * 16, &y[(my * 16 + r) * W + mx * 16], 16);
                for (int r = 0; r < 8; ++r) {
                    std::memcpy(cbm + r * 8, &cb[(my * 8 + r) * (W / 2) + mx * 8], 8);
                    std::memcpy(crm + r * 8, &cr[(my * 8 + r) * (W / 2) + mx * 8], 8);
                }
                core.CscRgb16(ym, cbm, crm, true, mb.data());
                for (int r = 0; r < 16; ++r)
                    differing16 += std::memcmp(mb.data() + r * 32, &r16[((my * 16 + r) * W + mx * 16) * 2], 32) != 0;
            }
    }
    CHECK(differing16 == 0);
}

// The single precision IDCT gives the double reference's output: random blocks from sparse to full, large and small
// coefficients, DC-only blocks over the whole range, and exact .5 sums.
static void testIdctSame() {
    uint32_t seed = 12345;
    auto next = [&] { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
    int16_t in[64], a[64], b[64];
    bool same = true;
    for (int n = 0; n < 400000 && same; ++n) {
        std::memset(in, 0, sizeof in);
        const int count = 1 + int(next() % (n % 4 == 0 ? 64 : 6));
        const int range = n % 3 == 0 ? 4096 : n % 3 == 1 ? 256 : 16;
        for (int k = 0; k < count; ++k) {
            const int pos = n % 5 == 0 ? int(next() % 64) : int(next() % 16);
            in[pos] = int16_t(int(next() % unsigned(range)) - range / 2);
        }
        if (n % 7 == 0) in[63] = int16_t(n & 1);  // mismatch control's odd coefficient
        MMI::IpuIdctReference(in, a);
        MMI::IpuIdct(in, b);
        same = std::memcmp(a, b, sizeof a) == 0;
    }
    for (int dc = -2048; dc < 2048 && same; ++dc) {
        std::memset(in, 0, sizeof in);
        in[0] = int16_t(dc);
        MMI::IpuIdctReference(in, a);
        MMI::IpuIdct(in, b);
        same = std::memcmp(a, b, sizeof a) == 0;
        in[1] = 4, in[8] = -4;
        MMI::IpuIdctReference(in, a);
        MMI::IpuIdct(in, b);
        same = same && std::memcmp(a, b, sizeof a) == 0;
    }
    CHECK(same);
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--data") return dataTests(false);
    if (argc > 1 && std::string(argv[1]) == "--usa") return dataTests(true);
    const fs::path dir = fs::temp_directory_path() /
                         ("fsw_media_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    testIpuTables();
    testIdecFlat();
    testIdecQuantEscape();
    testIdctSame();
    testMacroblockOrder();
    testIpuStreamAndAudio(dir);
    testAdpcm();
    testPss(dir);
    testCrcAndTable();
    testFastYuv();
    fs::remove_all(dir);
    std::printf("media_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}
