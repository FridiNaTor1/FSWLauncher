#pragma once

#include "media/yuv_fast.h"
#include "render/workers.h"
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace fsw::vita {
// The stream owns timing and playback range. This reader owns two pipeline
// stages. While one worker converts frame N, the other reads N+1. The
// caller joins both before changing indices or swapping their buffers.
class PanelReel {
    std::ifstream input;
    int width = 0, height = 0, frames = 0, next = 0, pending = -1;
    bool ready = false;
    std::vector<uint8_t> planes, incoming, pixels;
    render::Worker reader, converter;

    bool read(int index, std::vector<uint8_t>& dst) {
        if (index != next && !input.seekg(std::streamoff(index) * dst.size())) return false;
        if (!input.read(reinterpret_cast<char*>(dst.data()), dst.size())) return false;
        next = index + 1;
        return true;
    }

    void convert(uint8_t* output) const {
        const auto* y = planes.data();
        const auto* cb = y + width * height;
        MMI::FastYuvToRgba::Shared().rows(
            {width, height, y, cb, cb + width * height / 4, width, width / 2}, output, 0, height);
    }

    void prefetch(int index) {
        pending = index;
        reader.start([](void* p) {
            auto& reel = *static_cast<PanelReel*>(p);
            reel.ready = reel.read((reel.pending + 1) % reel.frames, reel.incoming);
        }, this, 2);
    }

public:
    ~PanelReel() {
        reader.wait();
        converter.wait();
    }

    bool open(const std::filesystem::path& path, int w, int h, int count) {
        if (input.is_open() || w <= 0 || h <= 0 || ((w | h) & 1) || w > 2048 || h > 2048 || count <= 0)
            return false;
        input.open(path, std::ios::binary | std::ios::ate);
        const int bytes = w * h * 3 / 2;
        if (!input || input.tellg() != int64_t(bytes) * count || !input.seekg(0)) return false;
        width = w;
        height = h;
        frames = count;
        planes.resize(bytes);
        incoming.resize(bytes);
        pixels.resize(w * h * 4);
        return true;
    }

    bool decode(int index, uint8_t* output) {
        if (index < 0 || index >= frames) return false;
        converter.wait();
        reader.wait();
        if (pending == index) {
            std::memcpy(output, pixels.data(), pixels.size());
        } else {
            // Prime the pipeline on first use or a jump. The next read
            // can already overlap the requested picture's conversion.
            if (!read(index, planes)) return false;
            prefetch(index);
            convert(output);
            reader.wait();
        }
        if (!ready) {
            // The requested picture succeeded. Retry the missing one
            // from the archive only if playback actually reaches it.
            pending = -1;
            return true;
        }
        planes.swap(incoming);
        prefetch((index + 1) % frames);
        converter.start([](void* p) {
            auto& reel = *static_cast<PanelReel*>(p);
            reel.convert(reel.pixels.data());
        }, this);
        return true;
    }
};
}
