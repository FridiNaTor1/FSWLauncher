#pragma once

#include "media/mpeg2video.h"
#include "platform/vita_formats.h"
#include <filesystem>
#include <memory>

namespace fsw::vita {
std::filesystem::path encoderPath();
bool indexMovie(std::istream& video, std::ostream& index, const Movie& info);

// Start the bundled program on the first picture, once the geometry and timing are known.
// Closing the input and waiting for the last pictures also runs on cancellation.
class Encoder {
public:
    Movie info;
    explicit Encoder(const std::filesystem::path& base, int qp = 23);
    ~Encoder();
    bool frame(const MMI::YuvFrame& f);
    bool finish();

private:
    struct Process;
    std::unique_ptr<Process> child;
    std::filesystem::path base;
    int qp;
};
}
