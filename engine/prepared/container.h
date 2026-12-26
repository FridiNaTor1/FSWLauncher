#pragma once

#include <cstdint>
#include <functional>
#include <istream>
#include <ostream>
#include <span>
#include <vector>

namespace fsw::prepared {
using Bytes = std::span<const uint8_t>;
using Buffer = std::vector<uint8_t>;

inline constexpr uint32_t version = 2;
// The first four are the first game's, the others Ten Hammers' (fswth/prepared/level.h).
enum class Section : uint32_t { Image = 1, Model, GxmTexture, GxmGeometry, Head, Block, File, Texture, Geometry, Last = Geometry };

struct Source {
    uint32_t size, checksum;
    bool operator==(const Source&) const = default;
};
Source identify(Bytes data, Bytes tail = {});

// Whether readers check the bytes they load. The handheld's CPU needs over a second per level for it. There the
// launcher has hashed the finished pack, so a normal boot clears this and [vita] full_check=1 keeps it: sizes,
// the directory and the match with the level's textures and models are always checked.
inline bool checkBytes = true;
// The key a loader passes to Reader::open: identify(), or the size alone without checkBytes.
Source sourceKey(Bytes data, Bytes tail = {});

// A shared image bank entry, or a saved position in a checked level
// for CPU users after the upload and the level directory are gone.
struct ImageRef {
    uint64_t offset;
    Source image;
    bool seek(std::istream& stream) const;
};
static_assert(sizeof(ImageRef) == 16);

// Payloads are contiguous in import order. The small trailing table
// lets Prepare write a level without holding it in memory a second time.
struct Entry {
    Section section;
    uint32_t key, size, checksum;
};
class Writer {
public:
    Writer(std::ostream& stream, Source source);
    bool append(Section section, uint32_t key, Bytes bytes);
    // For encoders that emit a header and several pieces of payload.
    // A record must be filled exactly before the next begin or finish.
    bool begin(Section section, uint32_t key, size_t size);
    bool write(Bytes bytes);
    bool finish();

private:
    std::ostream& out;
    Source source;
    std::vector<Entry> entries;
    size_t remaining = 0;
    bool failed = false;
};

// Verification reports the number of bytes just checked. Returning
// false stops readback before the launcher publishes the file.
using VerifyProgress = std::function<bool(size_t)>;

// A decoder can validate its header before allocating the body and read
// directly into the upload buffer. Every consumed byte contributes to the CRC.
class Record {
public:
    bool read(void* data, size_t size);
    bool drain(Buffer& scratch, const VerifyProgress& progress);
    size_t remaining() const { return left; }

    template<class Decode>
    static bool readAt(std::istream& stream, ImageRef ref, Decode decode) {
        return ref.seek(stream) && checked(stream, ref.image, decode);
    }

    static constexpr uint32_t maxSize = 64u << 20;

private:
    friend class Reader;
    template<class Decode>
    static bool checked(std::istream& stream, Source expected, Decode decode) {
        Record record(stream, expected.size);
        return decode(record) && !record.remaining() && (!checkBytes || record.checksum == expected.checksum) && stream;
    }
    Record(std::istream& stream, size_t size) : input(stream), left(size) {}
    std::istream& input;
    size_t left;
    uint32_t checksum = 0;
};

class Reader {
public:
    bool open(std::istream& stream, Source expected) { return expected.size && open(stream, &expected); }
    // Null: a level whose source is not there to compare with.
    bool open(std::istream& stream, const Source* expected);
    std::span<const Entry> directory() const { return entries; }
    bool seek(size_t index);
    bool next(Section section, uint32_t key, Buffer& bytes);
    template<class Decode>
    bool consume(Section section, uint32_t key, Decode decode, ImageRef* ref = nullptr) {
        if (!in || cursor == entries.size()) return false;
        const auto& e = entries[cursor];
        if (section != e.section || key != e.key) return false;
        const Source payload{e.size, e.checksum};
        if (!Record::checked(*in, payload, decode)) {
            in = nullptr;
            return false;
        }
        if (ref) *ref = {offset, payload};
        offset += e.size;
        ++cursor;
        return true;
    }
    bool complete() const { return in && cursor == entries.size(); }
    bool verify(const VerifyProgress& progress = {});

private:
    std::istream* in = nullptr;
    std::vector<Entry> entries;
    size_t cursor = 0;
    uint64_t offset = 0;
};
}  // namespace fsw::prepared
