#pragma once

#include "prepared/container.h"

#include <iostream>
#include <unordered_map>

namespace fsw::prepared {

// Big, repeated mip chains go in one flat store.
class ImageBank {
public:
    explicit ImageBank(std::iostream& file) : stream(file) {}
    bool share(Buffer& image);
    bool verify(const VerifyProgress& progress = {});
    uint64_t size() const { return length; }

    template<class Decode>
    static bool read(std::istream& input, ImageRef ref, Decode decode) {
        return ref.image.size >= threshold && Record::readAt(input, ref, decode);
    }

private:
    static constexpr unsigned threshold = 64 * 1024;
    std::iostream& stream;
    uint64_t length = 0;
    std::unordered_multimap<uint32_t, ImageRef> index;
};

}  // namespace fsw::prepared
