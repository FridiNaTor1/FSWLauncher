#include "prepared/bank.h"

#include <array>
#include <algorithm>
#include <cstring>

namespace fsw::prepared {

bool ImageBank::share(Buffer& image) {
    if (image.size() < threshold) return true;
    if (image.size() > Record::maxSize) return false;
    const Source source = identify(image);
    ImageRef ref{length, source};
    const auto matches = index.equal_range(source.checksum);
    for (auto i = matches.first; i != matches.second; ++i) {
        const auto& candidate = i->second;
        if (candidate.image != source) continue;
        // A CRC match only locates a candidate. Compare all bytes before
        // sharing, including padding and small mips.
        if (!stream.seekg(std::streamoff(candidate.offset))) return false;
        std::array<char, 16384> scratch;
        size_t at = 0;
        while (at < image.size()) {
            const auto n = std::min(image.size() - at, scratch.size());
            if (!stream.read(scratch.data(), n)) return false;
            if (std::memcmp(scratch.data(), image.data() + at, n)) break;
            at += n;
        }
        if (at == image.size()) {
            ref = candidate;
            break;
        }
    }
    if (ref.offset == length) {
        if (!stream.seekp(std::streamoff(length)).write(reinterpret_cast<const char*>(image.data()), image.size()))
            return false;
        length += image.size();
        index.emplace(source.checksum, ref);
    }
    image.resize(sizeof ref);
    std::memcpy(image.data(), &ref, sizeof ref);
    return true;
}

bool ImageBank::verify(const VerifyProgress& progress) {
    // Verify once in file order before publishing the new store.
    std::vector<ImageRef> refs;
    for (const auto& entry : index) refs.push_back(entry.second);
    std::sort(refs.begin(), refs.end(), [](auto& a, auto& b) { return a.offset < b.offset; });
    if (!stream.seekg(0, std::ios::end) || stream.tellg() != std::streamoff(length)) return false;
    Buffer scratch;
    for (const auto& ref : refs) {
        if (!Record::readAt(stream, ref, [&](Record& record) { return record.drain(scratch, progress); }))
            return false;
    }
    return true;
}

}  // namespace fsw::prepared
