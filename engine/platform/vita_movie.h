#pragma once

#include "platform/vita_formats.h"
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
    unsigned pitch = 0;      // of the pictures as the decoder writes them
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
    std::string file;  // its name, for the log

    // The game goes on without a film that can't be played: the log says which one it was, and why
    bool check(int status, const char* action) const {
        if (status >= 0) return true;
        std::fprintf(stderr, "AVC %s (%ux%u): %s failed %08x\n", file.c_str(), unsigned(info.width), unsigned(info.height),
                     action, unsigned(status));
        return false;
    }
    bool refuse(const char* why) const {
        std::fprintf(stderr, "AVC %s (%ux%u): %s\n", file.c_str(), unsigned(info.width), unsigned(info.height), why);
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
    std::vector<uint8_t> cached;  // the last picture's Y, Cb, Cr planes, one after the other (cached memory)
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
        if (!index) return false;  // it was never prepared
        file = path.filename().string();
        video.rdbuf()->pubsetbuf(streamBuffer.data(), std::streamsize(streamBuffer.size()));
        video.open(path.string() + ".h264", std::ios::binary);
        if (!index.read(reinterpret_cast<char*>(&info), sizeof info) || !info.valid()) return refuse("no index of a film");
        if (!video) return refuse("the .h264 beside the index is missing");
        if ((info.width | info.height) & 15) return refuse("the decoder takes multiples of 16 only");
        std::vector<uint32_t> sizes(info.frames);
        if (!index.read(reinterpret_cast<char*>(sizes.data()), sizes.size() * 4)) return refuse("the index is cut short");
        offsets.assign(size_t(info.frames) + 1, 0);
        for (uint32_t i = 0; i < info.frames; ++i) {
            if (!sizes[i] || sizes[i] > 8 * 1024 * 1024) return refuse("a wrong length in the index");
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
            std::fprintf(stderr, "AVC %s (%ux%u): the library is open for %ux%u\n", file.c_str(), unsigned(info.width),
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
        pitch = decodedPitch(info.width);
        // Decoder output: physically contiguous (uncached), copied once per picture into a cached buffer.
        const unsigned yuvBytes = (pitch * info.height * 3 / 2 + 0xFFFFF) & ~0xFFFFFu;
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
        frame.framePitch = frame.frameWidth = pitch;
        frame.frameHeight = info.height;
        frame.pPicture[1] = yuv + pitch * info.height;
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
        if (pitch == info.width) {
            std::memcpy(cached.data(), yuv, cached.size());
        } else {
            uint8_t* to = cached.data();
            const uint8_t* from = yuv;
            const auto lines = [&](size_t width, size_t step, size_t count) {
                for (; count; --count, to += width, from += step) std::memcpy(to, from, width);
            };
            lines(info.width, pitch, info.height);
            lines(info.width / 2, pitch / 2, info.height);  // Cb, then Cr
        }
        copyUs += sceKernelGetProcessTimeWide() - copy;
        ++delivered;
        ++pictures;
        return true;
    }
};

// Full-screen movies (PlayMovie): the decoder plus the .pcm sidecar, played front to back.
class AvcMovie : public AvcDecoder {
    std::ifstream audio;
    int64_t silence = 0;

public:
    size_t samples = 0;
    uint64_t waitUs = 0;  // the caller's time spent waiting for a picture
    ~AvcMovie() {
        for (auto* w : {&decodeLane, &reader}) w->wait();
    }

    // `sound`: another one than the film's own
    bool open(const std::filesystem::path& path, const std::filesystem::path& sound = {}) {
        if (!AvcDecoder::open(path)) return false;
        audio.open(sound.empty() ? path.string() + ".pcm" : sound.string(), std::ios::binary | std::ios::ate);
        if (!audio || audio.tellg() < 0 || audio.tellg() % 4) return false;
        silence = int64_t(info.audioDelayUs) * 48000 / 1000000;
        samples = std::max<int64_t>(0, int64_t(audio.tellg()) / 4 + silence);
        audio.seekg(std::max<int64_t>(0, -silence) * 4);
        silence = std::max<int64_t>(0, silence);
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

    // The sound goes on from there
    void seekAudio(size_t frame) {
        reader.wait();
        ready.clear(), chunk.clear(), readPos = 0;
        audioEnd = chunkEnd = false;
        const int64_t at = int64_t(frame) - int64_t(info.audioDelayUs) * 48000 / 1000000;
        silence = std::max<int64_t>(0, -at);
        audio.clear();
        audio.seekg(std::max<int64_t>(0, at) * 4);
    }

    // The next picture (false: the end of the stream or a decode error). The hardware decoder works up to four
    // pictures ahead on a thread of its own and the sound is read ahead on another: done in line on the caller's
    // thread, a slow access unit (up to 38 ms) or memory card read held the shown picture past its VBlank.
    bool take() {
        pump();
        if (queued.empty() && decoding) {
            const uint64_t t0 = sceKernelGetProcessTimeWide();
            decodeLane.wait();
            waitUs += sceKernelGetProcessTimeWide() - t0;
            collect();
        }
        if (queued.empty()) return false;
        shownSlot = queued.front();
        queued.erase(queued.begin());
        pump();
        if (reader.poll()) {
            takeAudio();
            if (buffered() < kAudioAhead && !audioEnd) {
                chunkWant = kAudioAhead - buffered();
                reader.start([](void* p) { static_cast<AvcMovie*>(p)->readJob(); }, this, 1);
            }
        }
        return true;
    }
    // The Y, Cb and Cr planes of the picture taken last.
    const uint8_t* planes() const { return slots[shownSlot].data(); }

private:
    static constexpr size_t kAudioAhead = 24000;  // stereo frames read ahead (0.5 s)
    std::vector<int16_t> ready, chunk;           // the caller's sound, the reader's new read
    size_t readPos = 0, chunkWant = 0;
    bool audioEnd = false, chunkEnd = false;
    // Decoded pictures (YUV 4:2:0): one shown, up to four decoded ahead or decoding (a logo's access units take
    // 8-38 ms on the console, so the decoder gets ahead where it can).
    static constexpr int kSlots = 5;
    std::vector<uint8_t> slots[kSlots];
    std::vector<int> queued;  // decoded, oldest first
    int decodingSlot = -1, shownSlot = 0;
    bool decoding = false, decodedOk = false, decodeEnd = false;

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
            if (i == shownSlot || std::find(queued.begin(), queued.end(), i) != queued.end()) continue;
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
    // declared last: joined before the buffers go
    fsw::render::Worker decodeLane, reader;
};

// The in-game IPU streams' pictures (MMI::IPUSTREAM::SetPlaneDecoder) from their prepared AVC: the stream keeps its
// own clock, play range and loop; this hands it the Y, Cb and Cr planes of picture `index`, which the texture unit
// converts when they are drawn. After each picture the next one is decoded on core 1 while the game shows this one.
class AvcFrames {
    AvcDecoder avc;
    int aheadIndex = -1;  // the picture the producer decodes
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
    fsw::render::Worker producer;  // lane 1: the next picture (declared last: joined first)

public:
    // dev timing for boot.log
    uint64_t waitUs = 0, copyUs = 0;
    unsigned hits = 0, misses = 0, restarts = 0, skipped = 0;
    std::string name;

    ~AvcFrames() {
        producer.wait();
        if (const unsigned n = avc.pictures) {
            const unsigned asked = std::max(1u, hits + misses);
            std::fprintf(stderr, "AVC frames %s: %u pictures (%u decoded ahead, %u on request, %u restarts, %u "
                         "decoded only to skip); ms per picture decode %.2f copy %.2f; game thread per picture wait "
                         "%.2f copy %.2f; %u drains\n", name.c_str(), n, hits, misses, restarts, skipped,
                         avc.decodeUs / 1000.0 / n, avc.copyUs / 1000.0 / n, waitUs / 1000.0 / asked,
                         copyUs / 1000.0 / asked, unsigned(avc.drains));
        }
    }

    // False when the prepared movie is missing or does not match the stream (the caller keeps the IPU decoder).
    bool open(const std::filesystem::path& path, int width, int height, int frames) {
        if (!avc.open(path)) return false;
        if (int(avc.info.width) == width && int(avc.info.height) == height && int(avc.info.frames) == frames)
            return true;
        std::fprintf(stderr, "AVC frames %s: %ux%u x %u, the stream is %dx%d x %d\n", path.string().c_str(),
                     unsigned(avc.info.width), unsigned(avc.info.height), unsigned(avc.info.frames), width, height,
                     frames);
        return false;
    }

    // Picture `index` decoded only (development checks).
    bool reach(int index) {
        producer.wait();
        return index >= 0 && index < int(avc.info.frames) && seek(index);
    }

    // MMI::IPUSTREAM's plane decoder: picture `index` into `output` (width * height * 3 / 2 bytes).
    bool decode(int index, uint8_t* output) {
        if (index < 0 || index >= int(avc.info.frames)) return false;
        const uint64_t t0 = sceKernelGetProcessTimeWide();
        producer.wait();
        ++(avc.current() == index ? hits : misses);
        if (!seek(index)) return false;
        const uint64_t t1 = sceKernelGetProcessTimeWide();
        waitUs += t1 - t0;
        std::memcpy(output, avc.cached.data(), avc.cached.size());
        copyUs += sceKernelGetProcessTimeWide() - t1;
        aheadIndex = index + 1;
        if (aheadIndex < int(avc.info.frames))
            producer.start([](void* p) {
                auto& self = *static_cast<AvcFrames*>(p);
                self.seek(self.aheadIndex);
            }, this, 1);
        return true;
    }
};
}
