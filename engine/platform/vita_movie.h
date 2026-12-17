#pragma once

#include "platform/vita_formats.h"
#include "media/mpeg2video.h"
#include "media/yuv_fast.h"
#include "render/workers.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <filesystem>
#include <malloc.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/sysmodule.h>
#include <psp2/videodec.h>

// The Vita SDK ships the drain stub without a header declaration.
extern "C" int sceAvcdecDecodeStop(const SceAvcdecCtrl* decoder, SceAvcdecArrayPicture* array_picture);

namespace fsw::vita {
// The hardware decoder over one prepared .avc / .h264 pair: baseline access units in display order, with no B
// pictures or audio interleaving, so the n-th picture out of a run that starts at an IDR access unit k is k + n.
// Every movie the Vita plays goes through it: the full-screen PSS / Bink movies (AvcMovie) and the in-game IPU
// streams (AvcFrames).
class AvcDecoder {
    static constexpr auto codec = SCE_VIDEODEC_TYPE_HW_AVCDEC;
    // The library is initialised once for all decoders open at the same time (for the first one's picture size).
    static inline int libraryUsers = 0;
    static inline unsigned libraryWidth = 0, libraryHeight = 0;
    static inline bool moduleLoaded = false;
    bool library = false, created = false;
    SceAvcdecQueryDecoderInfo query{};
    SceAvcdecCtrl decoder{};
    std::vector<char> streamBuffer = std::vector<char>(64 * 1024);  // (newlib reads 1 KiB per call without it)
    std::ifstream video;
    std::vector<uint64_t> offsets;  // access unit starts in .h264, one past the last at the end
    std::vector<uint8_t> unit;
    uint8_t* yuv = nullptr;
    SceUID frameBlock = -1, yuvBlock = -1;
    unsigned frameBytes = 0;
    uint32_t submitted = 0;  // next access unit to send
    int64_t position = -1;   // where `video` reads next
    uint32_t first = 0;      // the access unit the current run started at
    uint32_t delivered = 0;  // pictures out of the current run
    bool stopped = false;
    // The hardware sometimes takes an access unit without returning a picture (it is still decoding), and every
    // later call sends one unit and returns at most one picture, so units waiting inside the decoder never go down
    // again. On the console a movie decoded back to back reached 78-114 waiting units and the decoder refused the next
    // one (SCE_AVCDEC_ERROR_ES_BUFFER_FULL). Past kMaxWaiting, at the next IDR unit the decoder is drained (one
    // picture per request, as at the end of the movie) and made again; the run goes on from that IDR.
    static constexpr uint32_t kMaxWaiting = 32;
    bool draining = false;

    static bool check(int status, const char* action) {
        if (status >= 0) return true;
        std::fprintf(stderr, "AVC %s failed %08x\n", action, unsigned(status));
        return false;
    }
    bool create() {
        void* frameBase = nullptr;
        sceKernelGetMemBlockBase(frameBlock, &frameBase);
        decoder = {};
        decoder.frameBuf = {frameBase, frameBytes};
        created = frameBase && check(sceAvcdecCreateDecoder(codec, &decoder, &query), "create");
        return created;
    }

public:
    Movie info;
    std::vector<uint8_t> cached;  // the last picture's Y, Cb, Cr planes (cached memory)
    // dev timing for boot.log: microseconds per stage over all pictures
    uint64_t decodeUs = 0, copyUs = 0;
    uint32_t pictures = 0, drains = 0;

    AvcDecoder() = default;
    AvcDecoder(const AvcDecoder&) = delete;
    AvcDecoder& operator=(const AvcDecoder&) = delete;
    ~AvcDecoder() {
        if (created) sceAvcdecDeleteDecoder(&decoder);
        if (yuvBlock >= 0) sceKernelFreeMemBlock(yuvBlock);
        if (frameBlock >= 0) sceKernelFreeMemBlock(frameBlock);
        if (library && --libraryUsers == 0) {
            sceVideodecTermLibrary(codec);
            if (moduleLoaded) sceSysmoduleUnloadModule(SCE_SYSMODULE_AVCDEC);
            moduleLoaded = false;
        }
    }

    // Every access unit sent: with no picture left this is the end of the movie, not a decode error.
    bool inputDone() const { return submitted >= info.frames; }
    // The movie picture `cached` holds (-1 before the first).
    int64_t current() const { return delivered ? int64_t(first) + delivered - 1 : -1; }

    bool open(const std::filesystem::path& path) {
        std::ifstream index(path.string() + ".avc", std::ios::binary);
        video.rdbuf()->pubsetbuf(streamBuffer.data(), std::streamsize(streamBuffer.size()));
        video.open(path.string() + ".h264", std::ios::binary);
        if (!index.read(reinterpret_cast<char*>(&info), sizeof info) || !info.valid() ||
            ((info.width | info.height) & 15) || !video) return false;
        std::vector<uint32_t> sizes(info.frames);
        if (!index.read(reinterpret_cast<char*>(sizes.data()), sizes.size() * 4)) return false;
        offsets.assign(size_t(info.frames) + 1, 0);
        for (uint32_t i = 0; i < info.frames; ++i) {
            if (!sizes[i] || sizes[i] > 8 * 1024 * 1024) return false;
            offsets[i + 1] = offsets[i] + sizes[i];
        }
        position = 0;

        // The decoder library is normally resident; the real console rejected this load (0x805a1000) while Vita3K
        // accepted it, so a failure here is not fatal: the library calls below decide.
        if (!libraryUsers) {
            moduleLoaded = sceSysmoduleLoadModule(SCE_SYSMODULE_AVCDEC) >= 0;
            SceVideodecQueryInitInfoHwAvcdec init{sizeof init, info.width, info.height, 4, 1};
            if (!check(sceVideodecInitLibrary(codec, &init), "init")) {
                if (moduleLoaded) sceSysmoduleUnloadModule(SCE_SYSMODULE_AVCDEC);
                moduleLoaded = false;
                return false;
            }
            libraryWidth = info.width, libraryHeight = info.height;
        } else if (info.width > libraryWidth || info.height > libraryHeight) {
            std::fprintf(stderr, "AVC %ux%u: the library is open for %ux%u\n", unsigned(info.width),
                         unsigned(info.height), libraryWidth, libraryHeight);
            return false;
        }
        library = true;
        ++libraryUsers;
        query = {info.width, info.height, 4};
        SceAvcdecDecoderInfo mem{};
        if (!check(sceAvcdecQueryDecoderMemSize(codec, &query, &mem), "query")) return false;
        // The hardware decoder works on physically contiguous memory (a heap buffer only works in Vita3K).
        frameBytes = (mem.frameMemSize + 0xFFFFF) & ~0xFFFFFu;
        frameBlock = sceKernelAllocMemBlock("FSW avc frames", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, frameBytes, nullptr);
        if (frameBlock < 0) frameBlock = sceKernelAllocMemBlock("FSW avc frames", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, frameBytes, nullptr);
        if (!check(frameBlock, "frame memory")) return false;
        const size_t area = info.width * info.height;
        // Decoder output: physically contiguous (uncached), copied once per picture into a cached buffer for the
        // CPU's colour conversion.
        const unsigned yuvBytes = (unsigned(area * 3 / 2) + 0xFFFFF) & ~0xFFFFFu;
        yuvBlock = sceKernelAllocMemBlock("FSW avc picture", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, yuvBytes, nullptr);
        if (!check(yuvBlock, "picture memory")) return false;
        sceKernelGetMemBlockBase(yuvBlock, reinterpret_cast<void**>(&yuv));
        cached.resize(area * 3 / 2);
        return yuv && create();
    }

    // The last IDR access unit at or before `frame` (0 when there is none).
    uint32_t keyBefore(uint32_t frame) {
        uint8_t head[64];
        position = -1;
        for (uint32_t i = std::min(frame, info.frames - 1); i > 0; --i) {
            const size_t n = std::min<uint64_t>(sizeof head, offsets[i + 1] - offsets[i]);
            video.clear();
            if (!video.seekg(int64_t(offsets[i])) || !video.read(reinterpret_cast<char*>(head), n)) break;
            const int type = firstNalType(head, n);
            if (type == 7 || type == 5) return i;
        }
        return 0;
    }

    // Decode from access unit `key` (an IDR) with a new decoder: the next picture out is `key`.
    bool restart(uint32_t key) {
        if (key >= info.frames || frameBlock < 0) return false;
        if (created) sceAvcdecDeleteDecoder(&decoder);
        created = false;
        submitted = first = key;
        delivered = 0;
        stopped = false;
        draining = false;
        return create();
    }

    // The next picture's YUV in `cached` (false at the end of the stream or on a decode error).
    bool decodeNext() {
        if (!created || stopped || first + delivered >= info.frames) return false;
        SceAvcdecPicture picture{};
        picture.size = sizeof picture;
        auto& frame = picture.frame;
        frame.pixelType = SCE_AVCDEC_PIXELFORMAT_YUV420_RASTER;
        frame.framePitch = frame.frameWidth = info.width;
        frame.frameHeight = info.height;
        frame.pPicture[1] = yuv + info.width * info.height;
        frame.pPicture[0] = yuv;
        auto* ptr = &picture;
        SceAvcdecArrayPicture out{0, 1, &ptr};
        while (submitted < info.frames) {
            if (draining) {
                const uint64_t start = sceKernelGetProcessTimeWide();
                const int status = sceAvcdecDecodeStop(&decoder, &out);
                decodeUs += sceKernelGetProcessTimeWide() - start;
                if (!check(status, "drain")) return false;
                if (out.numOfOutput) break;
                // Every picture before the IDR is out: a new decoder from it.
                if (first + delivered != submitted)
                    std::fprintf(stderr, "AVC drain at %u: %u pictures out\n", unsigned(submitted),
                                 unsigned(first + delivered));
                sceAvcdecDeleteDecoder(&decoder);
                first = submitted;
                delivered = 0;
                draining = false;
                ++drains;
                if (!create()) return false;
                continue;
            }
            const uint64_t at = offsets[submitted], size = offsets[submitted + 1] - at;
            video.clear();
            if (position != int64_t(at) && !video.seekg(int64_t(at))) return false;
            unit.resize(size);
            if (!video.read(reinterpret_cast<char*>(unit.data()), size)) {
                position = -1;
                return false;
            }
            position = int64_t(at + size);
            const int type = submitted - (first + delivered) > kMaxWaiting ? firstNalType(unit.data(), unit.size()) : 0;
            if (type == 7 || type == 5) {
                draining = true;
                continue;
            }
            constexpr SceVideodecTimeStamp unset{UINT32_MAX, UINT32_MAX};
            SceAvcdecAu au{unset, unset, {unit.data(), uint32_t(unit.size())}};
            ++submitted;
            const uint64_t t0 = sceKernelGetProcessTimeWide();
            if (!check(sceAvcdecDecode(&decoder, &au, &out), "decode")) return false;
            decodeUs += sceKernelGetProcessTimeWide() - t0;
            if (out.numOfOutput) break;
        }
        // The hardware accepts one output slot. Drain into the same
        // contiguous raster buffer, one picture per consumer request.
        if (!out.numOfOutput) {
            const uint64_t start = sceKernelGetProcessTimeWide();
            const int status = sceAvcdecDecodeStop(&decoder, &out);
            decodeUs += sceKernelGetProcessTimeWide() - start;
            if (!check(status, "stop") || !out.numOfOutput) {
                stopped = true;
                std::fprintf(stderr, "AVC end: delivered %u/%u\n", unsigned(first + delivered), unsigned(info.frames));
                return false;
            }
        }
        const uint64_t copy = sceKernelGetProcessTimeWide();
        std::memcpy(cached.data(), yuv, cached.size());
        copyUs += sceKernelGetProcessTimeWide() - copy;
        ++delivered;
        ++pictures;
        return true;
    }

    MMI::YuvFrame cachedFrame() const {
        const int w = info.width, h = info.height;
        const auto* y = cached.data();
        const auto* cb = y + w * h;
        return {w, h, y, cb, cb + w * h / 4, w, w / 2};
    }
};

// Full-screen movies (PlayMovie): the decoder plus the .pcm sidecar, played front to back.
class AvcMovie : public AvcDecoder {
    std::ifstream audio;
    int64_t silence = 0;

public:
    std::vector<uint32_t> pixels;
    size_t samples = 0;
    uint64_t convertUs = 0;
    ~AvcMovie() {
        for (auto* w : {&decodeLane, &reader, &lanes[0], &lanes[1]}) w->wait();
    }

    bool open(const std::filesystem::path& path) {
        if (!AvcDecoder::open(path)) return false;
        audio.open(path.string() + ".pcm", std::ios::binary | std::ios::ate);
        if (!audio || audio.tellg() < 0 || audio.tellg() % 4) return false;
        silence = int64_t(info.audioDelayUs) * 48000 / 1000000;
        samples = std::max<int64_t>(0, int64_t(audio.tellg()) / 4 + silence);
        audio.seekg(std::max<int64_t>(0, -silence) * 4);
        silence = std::max<int64_t>(0, silence);
        pixels.resize(size_t(info.width) * info.height);
        for (auto& yuv : slots) yuv.resize(size_t(info.width) * info.height * 3 / 2);
        // the first half second before the first picture: later reads run ahead on the reader
        ready.reserve(kAudioAhead * 4);
        chunk.reserve(kAudioAhead * 2);
        chunkWant = kAudioAhead;
        readJob();
        takeAudio();
        return true;
    }

    // `count` stereo frames of the movie's sound, read ahead on the movie's own thread (prefetch): a memory card
    // read on the caller's thread held the shown picture past its VBlank now and then (up to 41 ms).
    bool readAudio(int16_t* dst, size_t count) {
        if (buffered() < count) {
            reader.wait();
            takeAudio();
        }
        const size_t have = std::min(buffered(), count);
        std::copy_n(ready.data() + readPos * 2, have * 2, dst);
        readPos += have;
        return have == count || (!audioEnd && readFile(dst + have * 2, count - have) == count - have);
    }

    // Full-screen movies: the next picture converts into the back buffer on two threads of the movie's own
    // (cores 1 and 2) while the caller shows the current picture and waits its VBlanks; take() finishes it. Not
    // the render helpers: presentation may use those meanwhile. The hardware decoder works up to four pictures
    // further ahead on a thread of its own, and the sound is read ahead on another: done in line on the caller's
    // thread, a slow access unit (up to 38 ms) or memory card read held the shown picture past its VBlank.
    void prefetch() {
        if (pixels.empty() || failed) return;
        pump();
        if (queued.empty() && decoding) {
            decodeLane.wait();
            collect();
        }
        if (queued.empty()) {
            failed = true;
            return;
        }
        const int k = queued.front();
        queued.erase(queued.begin());
        convertingSlot = k;
        pump();
        const int w = info.width, h = info.height;
        const auto* y = slots[k].data();
        frame = {w, h, y, y + w * h, y + w * h + w * h / 4, w, w / 2};
        back.resize(pixels.size());
        // Core 1 also runs the decoder's thread: it converts 2 / 5 of the rows, core 2 the rest (rows in pairs).
        const int split = h * 2 / 5 & ~1;
        bands[0] = {this, 0, split};
        bands[1] = {this, split, h};
        for (unsigned i = 0; i < 2; ++i) lanes[i].start(convert, &bands[i], i + 1);
        converting = true;
        if (reader.poll()) {
            takeAudio();
            if (buffered() < kAudioAhead && !audioEnd) {
                chunkWant = kAudioAhead - buffered();
                reader.start([](void* p) { static_cast<AvcMovie*>(p)->readJob(); }, this, 1);
            }
        }
    }
    // The prefetched picture in `pixels` (false: none, at the end of the stream or after a decode error); the
    // time spent waiting for it counts as conversion.
    bool take() {
        if (!converting) return false;
        const uint64_t t0 = sceKernelGetProcessTimeWide();
        for (auto& lane : lanes) lane.wait();
        convertUs += sceKernelGetProcessTimeWide() - t0;
        converting = false;
        convertingSlot = -1;
        pixels.swap(back);
        pump();
        return true;
    }

private:
    static constexpr size_t kAudioAhead = 24000;  // stereo frames read ahead (0.5 s)
    std::vector<int16_t> ready, chunk;           // the caller's sound, the reader's new read
    size_t readPos = 0, chunkWant = 0;
    bool audioEnd = false, chunkEnd = false;
    // Decoded pictures (YUV 4:2:0): one converting, up to four decoded ahead or decoding (a logo's access units
    // take 8-38 ms on the console, so the decoder gets ahead where it can).
    static constexpr int kSlots = 5;
    std::vector<uint8_t> slots[kSlots];
    std::vector<int> queued;  // decoded, oldest first
    int decodingSlot = -1, convertingSlot = -1;
    bool decoding = false, decodedOk = false, decodeEnd = false, failed = false;

    size_t buffered() const { return ready.size() / 2 - readPos; }
    // Frames read (fewer at the end of the file).
    size_t readFile(int16_t* dst, size_t count) {
        const size_t pad = std::min<int64_t>(count, silence);
        std::fill_n(dst, pad * 2, 0);
        silence -= pad;
        if (pad == count) return count;
        audio.read(reinterpret_cast<char*>(dst + pad * 2), std::streamsize((count - pad) * 4));
        return pad + size_t(std::max<std::streamsize>(0, audio.gcount())) / 4;
    }
    void readJob() {
        chunk.resize(chunkWant * 2);
        const size_t got = readFile(chunk.data(), chunkWant);
        chunk.resize(got * 2);
        chunkEnd = got < chunkWant;
    }
    // The reader's chunk joins the caller's sound (only while the reader is idle).
    void takeAudio() {
        // Drop what was played (at most the half second read ahead moves), so the buffer keeps its first
        // capacity: growing it reallocated and copied seconds of sound on the caller's thread (a 17 ms stall).
        ready.erase(ready.begin(), ready.begin() + readPos * 2);
        readPos = 0;
        ready.insert(ready.end(), chunk.begin(), chunk.end());
        chunk.clear();
        audioEnd = audioEnd || chunkEnd;
    }
    void collect() {
        decoding = false;
        if (decodedOk) queued.push_back(decodingSlot);
        else decodeEnd = true;
    }
    // Take a finished decode, then start the next one into a free slot.
    void pump() {
        if (decoding && decodeLane.poll()) collect();
        if (decoding || decodeEnd) return;
        for (int i = 0; i < kSlots; ++i) {
            if (i == convertingSlot || std::find(queued.begin(), queued.end(), i) != queued.end()) continue;
            decodingSlot = i;
            decoding = true;
            decodeLane.start([](void* p) {
                auto& m = *static_cast<AvcMovie*>(p);
                m.decodedOk = m.decodeNext();
                if (m.decodedOk) m.slots[m.decodingSlot].swap(m.cached);
            }, this, 1);
            return;
        }
    }
    static void convert(void* p) {
        auto& band = *static_cast<Band*>(p);
        MMI::FastYuvToRgba::Shared().rows(band.movie->frame, reinterpret_cast<uint8_t*>(band.movie->back.data()),
                                          band.first, band.last);
    }
    struct Band {
        AvcMovie* movie;
        int first, last;
    };
    std::vector<uint32_t> back;
    MMI::YuvFrame frame;
    Band bands[2];
    bool converting = false;
    // declared last: joined before the buffers go
    fsw::render::Worker decodeLane, reader, lanes[2];
};

// The in-game IPU streams' pictures (MMI::IPUSTREAM::SetFrameDecoder) from their prepared AVC: the stream keeps its
// own clock, play range and loop; this hands it picture `index` in the stream's own pixel format (RGB32, or the
// IPU's dithered RGB16 in a mission), the bytes the IPU's colour conversion gives for the same samples.
// After each picture the next one is decoded and converted on cores 1 and 2 while the game shows this one, so the
// game thread only copies a finished picture.
class AvcFrames {
    struct Band {
        AvcFrames* self;
        uint8_t* out;
        int first, last;
    };
    AvcDecoder avc;
    int bpp = 4;
    size_t bytes = 0;
    std::vector<uint8_t> ahead;  // picture `aheadIndex`, converted ahead; valid when aheadOk
    int aheadIndex = -1;
    bool aheadOk = false;
    Band bands[2];
    fsw::render::ReserveHelpers reserve;  // keeps the renderer's synchronous work off cores 1 and 2

    // Picture `index` in `avc.cached`: on through the decoder, or a new run from the last IDR at or before it
    // (backwards, a loop's restart, or a jump past the next IDR).
    bool seek(int index) {
        const int64_t now = avc.current();
        if (now == index) return true;
        if (index < now || index > now + 1) {
            const uint32_t key = avc.keyBefore(uint32_t(index));
            if (index < now || now < 0 || int64_t(key) > now + 1) {
                if (!avc.restart(key)) return false;
                ++restarts;
            }
        }
        while (avc.current() < index) {
            if (!avc.decodeNext()) return false;
            skipped += avc.current() < index;
        }
        return avc.current() == index;
    }
    void convert(const Band& band) const {
        const auto frame = avc.cachedFrame();
        if (bpp == 4) MMI::FastYuvToRgba::Shared().rows(frame, band.out, band.first, band.last);
        else MMI::FastYuvToRgba::Shared().rows16(frame, band.out, band.first, band.last);
    }
    // Decode and convert picture `index` into `out`: the lower half on core 2, the upper half on this thread.
    bool produce(int index, uint8_t* out) {
        if (!seek(index)) return false;
        const uint64_t t0 = sceKernelGetProcessTimeWide();
        const int h = int(avc.info.height), split = h / 4 * 2;
        bands[0] = {this, out, 0, split};
        bands[1] = {this, out, split, h};
        helper.start([](void* p) {
            auto& band = *static_cast<Band*>(p);
            band.self->convert(band);
        }, &bands[1], 2);
        convert(bands[0]);
        helper.wait();
        convertUs += sceKernelGetProcessTimeWide() - t0;
        return true;
    }
    fsw::render::Worker helper;    // lane 2: half of each conversion
    fsw::render::Worker producer;  // lane 1: the next picture (declared last: joined first)

public:
    // dev timing for boot.log
    uint64_t convertUs = 0, waitUs = 0, copyUs = 0;
    unsigned hits = 0, misses = 0, restarts = 0, skipped = 0;
    std::string name;

    ~AvcFrames() {
        producer.wait();
        helper.wait();
        if (const unsigned n = avc.pictures) {
            const unsigned asked = std::max(1u, hits + misses);
            std::fprintf(stderr, "AVC frames %s: %u pictures (%u converted ahead, %u on request, %u restarts, %u "
                         "decoded only to skip); ms per picture decode %.2f copy %.2f convert %.2f; game thread per "
                         "picture wait %.2f copy %.2f; %u drains\n", name.c_str(), n, hits, misses, restarts, skipped,
                         avc.decodeUs / 1000.0 / n, avc.copyUs / 1000.0 / n, convertUs / 1000.0 / n,
                         waitUs / 1000.0 / asked, copyUs / 1000.0 / asked, unsigned(avc.drains));
        }
    }

    // False when the prepared movie is missing or does not match the stream (the caller keeps the IPU decoder).
    bool open(const std::filesystem::path& path, int width, int height, int frames, int bytesPerPixel) {
        if ((bytesPerPixel != 4 && bytesPerPixel != 2) || !avc.open(path)) return false;
        if (int(avc.info.width) != width || int(avc.info.height) != height || int(avc.info.frames) != frames) {
            std::fprintf(stderr, "AVC frames %s: %ux%u x %u, the stream is %dx%d x %d\n", path.string().c_str(),
                         unsigned(avc.info.width), unsigned(avc.info.height), unsigned(avc.info.frames), width,
                         height, frames);
            return false;
        }
        bpp = bytesPerPixel;
        bytes = size_t(width) * height * bpp;
        ahead.resize(bytes);
        return true;
    }

    // Picture `index` decoded only (no conversion; development checks).
    bool reach(int index) {
        producer.wait();
        aheadOk = false;
        return index >= 0 && index < int(avc.info.frames) && seek(index);
    }

    // MMI::IPUSTREAM's frame decoder: picture `index` into `output` (width * height * bytes per pixel).
    bool decode(int index, uint8_t* output) {
        if (index < 0 || index >= int(avc.info.frames)) return false;
        const uint64_t t0 = sceKernelGetProcessTimeWide();
        producer.wait();
        const uint64_t t1 = sceKernelGetProcessTimeWide();
        waitUs += t1 - t0;
        if (aheadOk && aheadIndex == index) {
            std::memcpy(output, ahead.data(), bytes);
            copyUs += sceKernelGetProcessTimeWide() - t1;
            ++hits;
        } else {
            ++misses;
            if (!produce(index, output)) return false;
            waitUs += sceKernelGetProcessTimeWide() - t1;
        }
        aheadOk = false;
        aheadIndex = index + 1;
        if (aheadIndex < int(avc.info.frames)) {
            producer.start([](void* p) {
                auto& self = *static_cast<AvcFrames*>(p);
                self.aheadOk = self.produce(self.aheadIndex, self.ahead.data());
            }, this, 1);
        }
        return true;
    }
};
}
