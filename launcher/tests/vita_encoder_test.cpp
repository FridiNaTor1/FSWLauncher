// Exercise the same pipe, I420 strides, encoder and index writer used by Prepare.
// The release check also decodes this stream with ffprobe (check_encoder.py).
#include "vita_encoder.h"
#include <algorithm>
#include <vector>
#include <cstdio>
#include <fstream>

static int encode(const std::string& base, int w, int h, int count) {
    using namespace fsw::vita;
    const int pitch = w + 16;
    Encoder encoder(base);
    encoder.info.rate = 30000;
    encoder.info.scale = 1001;
    std::vector<uint8_t> y(pitch * h);
    std::vector<uint8_t> u(pitch * h / 4, 96), v(pitch * h / 4, 160);
    for (int i = 0; i < count; ++i) {
        std::fill(y.begin(), y.end(), uint8_t(24 + i * 3));
        if (!encoder.frame({w, h, y.data(), u.data(), v.data(), pitch, pitch / 2, i})) {
            std::fprintf(stderr, "Could not send %dx%d frame %d to bundled ffmpeg\n", w, h, i);
            return 1;
        }
    }
    if (!encoder.finish()) {
        std::fprintf(stderr, "Bundled ffmpeg or AVC indexing failed\n");
        return 1;
    }
    std::ifstream index(base + ".avc", std::ios::binary);
    std::ifstream video(base + ".h264", std::ios::binary);
    Movie info;
    if (!index.read(reinterpret_cast<char*>(&info), sizeof info) || !info.valid() ||
        info.width != unsigned(w) || info.height != unsigned(h) || info.frames != unsigned(count) ||
        info.rate != 30000 || info.scale != 1001)
        return 1;
    std::vector<uint8_t> unit;
    for (int i = 0; i < count; ++i) {
        if (!readAccessUnit(index, video, unit) || firstNalType(unit.data(), unit.size()) != (i % 60 ? 1 : 7))
            return 1;
    }
    return index.peek() == EOF && video.peek() == EOF ? 0 : 1;
}

int main() {
    // The PC installation also contains six small Bink panels with non-macroblock dimensions.
    return encode("Vita encoder test", 640, 480, 63) || encode("Vita panel test", 180, 130, 3);
}
