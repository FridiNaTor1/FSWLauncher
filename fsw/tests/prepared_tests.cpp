#include "prepared/records.h"
#include "prepared/level.h"
#include "prepared/bank.h"
#include "prepared/crc.h"
#include "prepared/gxm_import.h"
#include "render/compact_texture.h"

#include <cstring>
#include <iostream>
#include <random>
#include <sstream>

using namespace fsw;
using namespace fsw::prepared;

namespace {
int failures;
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " #x "\n"; ++failures; } } while (false)

void container() {
    CHECK(fileName("D:\\Chapters\\Shell.PAK", true) == "direct-shell.pak.fswl");
    CHECK(fileName("Chapters/CHAP1_1.PAK", false) == "disc-chap1_1.pak.fswl");
    CHECK(fileName("wrong:name", false).empty());
    const Buffer data{1, 3, 4, 2};
    auto source = identify(data);
    std::stringstream stream;
    Writer writer(stream, source);
    CHECK(writer.append(Section::Image, 7, data));
    CHECK(writer.append(Section::Model, 42, data));
    CHECK(writer.finish());
    CHECK(!writer.finish());
    Reader reader;
    CHECK(reader.open(stream, source));
    Buffer payload;
    CHECK(!reader.next(Section::Image, 8, payload));
    CHECK(reader.next(Section::Image, 7, payload) && payload == data);
    CHECK(!reader.complete());
    CHECK(reader.verify() && reader.complete());
    CHECK(!reader.next(Section::Model, 42, payload));
    CHECK(!reader.open(stream, identify(Buffer{1, 2, 3, 4})));
    const auto s = stream.str();
    auto valid = [&](std::string bytes) {
        std::istringstream in(bytes);
        return reader.open(in, source) && reader.verify();
    };
    CHECK(valid(s));
    CHECK(!valid(s + "x"));
    for (size_t i = 0; i < s.size(); ++i) {
        CHECK(!valid(s.substr(0, i)));
        auto b = s;
        b[i] ^= 1;  // includes revision, directory and payload
        CHECK(!valid(b));
    }
    {
        // The handheld's normal boot: no byte checks, but the sizes, the revision and the directory still count.
        checkBytes = false;
        const auto key = sourceKey(data);
        CHECK(key.size == source.size && key.checksum == 0);
        CHECK(!sourceKey({}).size);
        auto opens = [&](std::string bytes, Source expected) {
            std::istringstream in(bytes);
            return reader.open(in, expected) && reader.next(Section::Image, 7, payload) &&
                   reader.next(Section::Model, 42, payload) && reader.complete();
        };
        CHECK(opens(s, key) && payload == data);
        CHECK(!opens(s, {source.size + 1, 0}));
        for (size_t i = 0; i < s.size(); ++i) {
            CHECK(!opens(s.substr(0, i), key));
            auto b = s;
            b[i] ^= 1;
            const bool unchecked = (i >= 12 && i < 16) || (i >= 24 && i < 24 + 2 * data.size());
            CHECK(opens(b, key) == unchecked);
        }
        checkBytes = true;
        CHECK(sourceKey(data) == source);
    }
    // Partial writes have the same directory and CRC as whole records.
    std::ostringstream split;
    Writer parts(split, source);
    CHECK(parts.begin(Section::Image, 7, data.size()));
    CHECK(parts.write(Bytes(data).first(1)) && parts.write(Bytes(data).subspan(1)));
    CHECK(parts.append(Section::Model, 42, data) && parts.finish() && split.str() == s);
    std::ostringstream broken;
    Writer interrupted(broken, source);
    CHECK(interrupted.begin(Section::Image, 0, 5) && interrupted.write(data));
    CHECK(!interrupted.finish() && !interrupted.append(Section::Image, 1, data));
    CHECK(!interrupted.write(Bytes(data).first(1)) && !interrupted.finish());
    Writer overrun(broken, source);
    CHECK(overrun.begin(Section::Model, 0, 3) && !overrun.write(data) && !overrun.finish());
    Writer missing(broken, source);
    CHECK(!missing.write(data) && !missing.finish());
    Writer bad(stream, source);
    CHECK(!bad.append(Section::Model, 0, {}) && !bad.finish());
}

template<class Read>
void checkSizes(Buffer bytes, Read read) {
    CHECK(read(bytes));
    for (size_t i = 0; i < bytes.size(); i += 1 + bytes.size() / 200)
        CHECK(!read(Bytes(bytes).first(i)));
    bytes.push_back(0);
    CHECK(!read(bytes));
}

void handheld() {
    // Two texture indices around an in-pak volume. Use a large block chain
    // so the runtime mip limit discards more than one scratch buffer.
    vita::Texture t;
    t.width = t.height = 512;
    t.levels = 3;
    t.bits = 4;
    t.format = vita::Texture::Ubc1;
    t.packed = 0x09930c29;
    const size_t second = sizeof t + t.bytes();
    Buffer images(second + 128);
    for (size_t i = 0; i < images.size(); ++i) images[i] = uint8_t(i);
    std::memcpy(images.data(), &t, sizeof t);
    t = {};
    t.index = 2;
    t.width = 2;
    t.height = 1;
    t.bits = 32;
    t.levels = 1;
    t.swizzled = t.minAlpha = 1;
    std::memcpy(images.data() + second, &t, sizeof t);
    const auto source = identify(images);
    CHECK(portableCrc(images) == source.checksum);
    // Unaligned spans and every possible tail after the last eight-byte slice.
    for (size_t offset = 0; offset < 8; ++offset) {
        for (size_t length = 0; length < 64; ++length) {
            const auto bytes = Bytes(images).subspan(127 + offset, length);
            CHECK(portableCrc(bytes) == identify(bytes).checksum);
            CHECK(portableCrc(bytes, source.checksum) == identify(images, bytes).checksum);
        }
    }
    for (size_t i : {0u, 1u, 63u, 1025u, unsigned(images.size())}) {
        auto a = Bytes(images).first(i), b = Bytes(images).subspan(i);
        CHECK(identify(a, b) == source && portableCrc(b, portableCrc(a)) == source.checksum);
    }
    Buffer geometry(2 * 65536 + 7);
    for (size_t i = 0; i < geometry.size(); ++i) geometry[i] = uint8_t(i / 257);
    std::stringstream stream;
    CHECK(writeGxm(stream, source, images, geometry));
    GxmLevel level;
    CHECK(!level.open(stream, source, 2, true));
    CHECK(!level.open(stream, source, 3, false));
    CHECK(level.open(stream, source, 3, true) && level.textures().size() == 2);
    Buffer bytes;
    CHECK(!level.texture(2, t, bytes));
    CHECK(level.texture(1, t, bytes) && t.index == 2 && !t.swizzled && bytes.size() == 32);
    ImageRef base{}, small{};
    CHECK(level.texture(0, t, bytes, 128, false, false, &base) && t.dropped == 2 && t.width == 128 && t.levels == 1);
    CHECK(bytes.size() == 8192 && std::equal(bytes.begin(), bytes.end(), images.begin() + second - 8192));
    CHECK(level.texture(1, t, bytes, 0, true, false, &small) && t.swizzled && bytes.size() == 8);
    bytes.resize(geometry.size());
    CHECK(level.geometry.read(reinterpret_cast<char*>(bytes.data()), 65533));
    CHECK(!level.complete() && !level.texture(0, t, images));
    CHECK(level.geometry.read(reinterpret_cast<char*>(bytes.data() + 65533), bytes.size() - 65533));
    CHECK(bytes == geometry && level.complete() && level.geometry.peek() == EOF);

    const auto raw = stream.str();
    // Sky and font reads after the upload. No level header, geometry or
    // directory is needed on this open. Keep the original checksum even
    // if a different, internally consistent level replaces this file.
    auto reread = [&](ImageRef ref, unsigned index, std::string_view file) {
        std::istringstream in{std::string(file)};
        return GxmLevel::reread(in, ref, index, t, bytes, 128);
    };
    CHECK(base.offset == 24 && small.offset == 24 + second && small.image.size == 128);
    const auto payload = std::string_view(raw).substr(0, 24 + images.size());
    CHECK(reread(small, 2, payload) && !t.swizzled && bytes.size() == 32);
    CHECK(reread(base, 0, payload) && bytes.size() == 8192 && t.dropped == 2);
    CHECK(!reread(small, 1, raw));
    CHECK(!reread(small, 2, payload.substr(0, payload.size() - 1)));
    CHECK(!reread({UINT64_MAX, small.image}, 2, raw));
    CHECK(!reread({small.offset, {Record::maxSize + 1, 0}}, 2, raw));
    CHECK(!reread({}, 0, raw));
    auto replaced = images;
    replaced[sizeof t] ^= 1;  // skipped large mip
    replaced.back() ^= 1;     // padding
    std::stringstream replacement;
    CHECK(writeGxm(replacement, source, replaced, geometry));
    CHECK(!reread(base, 0, replacement.view()) && !reread(small, 2, replacement.view()));
    CHECK(!level.texture(2, t, bytes, 0, false, false, &small) && !small.image.size);

    // A valid directory can still omit a required upload. Slot 1 is
    // the only gap. It must identify a complete in-pak volume.
    Buffer pak(0x800 + 3 * 20 + 8);
    auto set = [&](size_t at, uint32_t value) { std::memcpy(pak.data() + at, &value, 4); };
    set(0, 3);
    set(4, 0x1e0);
    set(12 + 4, 20);
    set(12 + 4 * (31 + 1), pc::Pak::Base);
    set(12 + 4 * (62 + 1), 3);
    set(12 + 12 * 31, 8);
    set(12 + 12 * 31 + 4, 60);
    set(0x800 + 20 + 12, 0x11110039);
    auto open = [&](bool valid) {
        PakView view;
        CHECK(view.Load(pak) && view.TextureCount() == 3);
        std::stringstream full;
        const auto id = identify(pak);
        CHECK(writeGxm(full, id, images));
        GxmImport input;
        CHECK(!input.open(full, id, view, true));
        CHECK(!input.open(full, source, view, false));
        CHECK(input.open(full, id, view, false) == valid);
        CHECK(input.remaining() == (valid ? 2 : 0) && !input.complete());
        if (valid) {
            CHECK(input.next(t, bytes, 128, false, false) && !input.complete() && t.index == 0);
            CHECK(input.next(t, bytes, 128, false, false) && input.complete() && t.index == 2);
        }
        ImageRef ref = base;
        CHECK(!input.next(t, bytes, 0, false, false, &ref) && !ref.image.size);
    };
    open(true);

    // A complete FSM1 header with no meshes ends exactly on a chunk
    // boundary. A corrupt following chunk must not pass as normal EOF.
    set(12 + 4 * pc::Pak::Descriptor, 20);
    set(12 + 4 * (31 + pc::Pak::Descriptor), pc::Pak::Base);
    set(12 + 4 * (62 + pc::Pak::Descriptor), 1);
    for (bool extra : {false, true}) {
        PakView view;
        CHECK(view.Load(pak));
        const auto id = identify(pak);
        std::stringstream file;
        Writer writer(file, id);
        CHECK(writer.append(Section::GxmTexture, 0, Bytes(images).first(second)));
        CHECK(writer.append(Section::GxmTexture, 2, Bytes(images).subspan(second)));
        const uint32_t header[] = {0x314d5346, 0, 1, 0};
        CHECK(writer.append(Section::GxmGeometry, 0, {reinterpret_cast<const uint8_t*>(header), sizeof header}));
        if (extra) {
            const auto at = file.tellp();
            CHECK(writer.append(Section::GxmGeometry, 1, Bytes(images).first(1)));
            CHECK(writer.finish() && file.seekp(at).put(char(images[0] ^ 1)));
        } else CHECK(writer.finish());
        GxmImport input;
        scene::Scene scene;
        CHECK(input.open(file, id, view, true));
        CHECK(!input.buildScene(scene, false).ok);
        CHECK(input.next(t, bytes, 0, true, false) && input.next(t, bytes, 0, true, false));
        CHECK(!input.complete() && input.buildScene(scene, false).ok == !extra);
        CHECK(input.complete() == !extra);
    }

    set(0x800 + 20 + 4, 1);  // volume overrun
    open(false);
    set(0x800 + 20 + 4, UINT32_MAX);  // stripped
    open(false);
    set(0x800 + 20 + 4, 0);
    set(0x800 + 20 + 12, 0x01110c29);  // 2D texels retained for animation
    open(false);
    set(0, 0);
    set(0x178, 3 * 32);
    set(0x100, 3);
    pak.resize(0x800 + 3 * 32);
    open(false);  // disc uploads are dense

    // Split the first header byte by byte. The next write straddles the
    // padding and the following header. No whole image retained until finish.
    std::ostringstream sink;
    GxmWriter producer(sink, source);
    for (size_t i = 0; i < 63; ++i) producer.textures.put(char(images[i]));
    const auto* data = reinterpret_cast<const char*>(images.data());
    CHECK(producer.textures.write(data + 63, second + 7 - 63));
    CHECK(sink.tellp() == std::streamoff(24 + second));
    CHECK(producer.textures.write(data + second + 7, images.size() - second - 7));
    CHECK(producer.finish(geometry) && sink.str() == raw);
    CHECK(!producer.finish() && !producer.textures.put('x'));
    for (size_t length : {second + 1, second + sizeof t, images.size() - 1}) {
        std::ostringstream unfinished;
        GxmWriter partial(unfinished, source);
        CHECK(partial.textures.write(data, length) && !partial.finish(geometry));
    }
    std::ostringstream broken;
    GxmWriter interrupted(broken, source);
    CHECK(interrupted.textures.write(data, sizeof t));
    broken.setstate(std::ios::badbit);
    CHECK(!interrupted.textures.put('x') && !interrupted.finish());

    for (size_t at : {size_t(24 + 64), 24 + images.size() - 1, 24 + images.size() + 131072}) {
        auto damaged = raw;
        damaged[at] ^= 1;
        std::istringstream input(damaged);
        CHECK(level.open(input, source, 3, true));
        if (level.texture(0, t, bytes, 128) && level.texture(1, t, bytes)) {
            level.geometry.ignore(geometry.size());
            CHECK(level.geometry.gcount() == 131072);
        }
        CHECK(!level.complete());
    }

    // Structurally invalid records with valid checksums.
    auto invalid = [&](Section section, uint32_t key, Bytes payload) {
        std::stringstream s;
        Writer writer(s, source);
        CHECK(writer.append(Section::GxmTexture, 0, Bytes(images).first(second)));
        CHECK(writer.append(section, key, payload) && writer.finish());
        if (level.open(s, source, 3, section == Section::GxmGeometry)) {
            CHECK(section == Section::GxmTexture && level.textures().size() == 2);
            CHECK(!level.texture(1, t, bytes));
        }
    };
    const auto last = Bytes(images).subspan(second);
    invalid(Section::GxmTexture, 0, last);
    invalid(Section::GxmTexture, 1, last);
    invalid(Section::GxmTexture, 2, last.first(64));
    auto wrongSize = Buffer(last.begin(), last.end());
    vita::Texture large;
    std::memcpy(&large, wrongSize.data(), sizeof large);
    large.width = large.height = 1024;
    std::memcpy(wrongSize.data(), &large, sizeof large);
    invalid(Section::GxmTexture, 2, wrongSize);
    invalid(Section::Model, 2, last);
    invalid(Section::GxmGeometry, 1, last);
    invalid(Section::GxmGeometry, 0, geometry);
    std::ostringstream out;
    CHECK(!writeGxm(out, source, Bytes(images).first(images.size() - 1)));
    std::memcpy(images.data() + second, images.data(), sizeof t);
    CHECK(!writeGxm(out, source, images));
}

void sharing() {
    std::stringstream stream;
    ImageBank bank(stream);
    const Buffer pixels(65536, 23);
    Buffer a = pixels, b = pixels, c = pixels, small{1, 2};
    ++c[50000];
    CHECK(bank.share(a) && bank.share(b) && bank.share(c) && bank.share(small));
    CHECK(small.size() == 2 && a.size() == sizeof(ImageRef) && a == b && b != c);
    CHECK(bank.size() == pixels.size() * 2 && bank.verify());
    auto readShared = [](std::istream& input, Buffer& bytes) {
        ImageRef ref{};
        if (bytes.size() != sizeof ref) return false;
        std::memcpy(&ref, bytes.data(), sizeof ref);
        return ImageBank::read(input, ref, [&](Record& record) {
            bytes.resize(record.remaining());
            return record.read(bytes.data(), bytes.size());
        });
    };
    CHECK(readShared(stream, a) && a == pixels);
    CHECK(readShared(stream, c) && c[50000] == 24);
    auto broken = b;
    broken[7] = 255;
    CHECK(!readShared(stream, broken));
    stream.seekp(500).put('x');
    CHECK(!bank.verify());
    CHECK(!readShared(stream, b));
}

void verification() {
    // A chain larger than the readback buffer with a partial final
    // chunk. A cancellation may arrive in the middle of one record.
    Buffer pixels((1 << 20) + 7, 41);
    const auto source = identify(pixels);
    std::stringstream level, images;
    Writer writer(level, source);
    CHECK(writer.append(Section::Image, 0, pixels) && writer.finish());
    ImageBank bank(images);
    CHECK(bank.share(pixels) && bank.size() == source.size);
    Reader reader;
    for (bool shared : {false, true}) {
        auto verify = [&](const VerifyProgress& progress) {
            if (shared) return bank.verify(progress);
            return reader.open(level, source) && reader.verify(progress);
        };
        size_t seen = 0;
        CHECK(!verify([&](size_t n) { seen += n; return false; }));
        CHECK(seen && seen < source.size);
        if (!shared) CHECK(!reader.complete());
        seen = 0;
        CHECK(verify([&](size_t n) { seen += n; return true; }));
        CHECK(seen == source.size);
        if (shared) {
            images.seekp(0, std::ios::end).put('x');
            CHECK(!bank.verify());
            images.str(images.str().substr(0, source.size));
        }
        // Every byte of the tail still participates in the CRC.
        auto& stream = shared ? images : level;
        stream.seekp(shared ? -1 : -1 - std::streamoff(sizeof(Entry)), std::ios::end).put('x');
        CHECK(!verify({}));
    }
}

void images() {
    for (unsigned stride : {1u, 2u, 4u}) {
        render::TextureImage img, decoded;
        img.width = 32;
        img.height = 16;
        for (int n : {512, 128, 32, 8, 2, 1}) {
            auto& mip = img.levels.emplace_back();
            for (int i = 0; i < n; ++i) {
                uint32_t c = ((i & 31) << 3) | ((i >> 5) << 11) | 0x80000000u;
                mip.push_back(stride == 1 ? i % 3 : stride == 2 ? c : c + 1);
            }
        }
        Buffer b;
        CHECK(encodeImage(img, b));
        checkSizes(b, [&](Bytes in) { return decodeImage(in, decoded); });
        CHECK(decoded.levels.size() == img.levels.size() && decoded.width == 32 && decoded.height == 16);
        if (stride == 4) CHECK(decoded.levels == img.levels);
        std::string raw(reinterpret_cast<const char*>(b.data()), b.size());
        std::istringstream input(raw);
        render::TextureImage streamed;
        auto read = [&](Record& record) { return readImage(record, streamed); };
        CHECK(Record::readAt(input, {0, identify(b)}, read));
        CHECK(streamed.levels == decoded.levels && streamed.compact->bytes == decoded.compact->bytes &&
              streamed.compact->palette == decoded.compact->palette);
        raw.back() ^= 1;
        std::istringstream damaged(raw), shortRead(raw.substr(0, raw.size() - 1));
        CHECK(!Record::readAt(damaged, {0, identify(b)}, read));
        CHECK(!Record::readAt(shortRead, {0, identify(b)}, read));
        auto extra = b;
        extra[8] = 7;
        extra.resize(extra.size() + 4);
        CHECK(!decodeImage(extra, decoded));
        CHECK((decoded.compact ? decoded.compact->stride : 4) == stride);
        for (bool allow : {false, true}) {
            render::TextureStore store;
            const auto id = store.createPrepared(decoded);
            CHECK(id && store.createPrepared(decoded) == id);
            auto other = img;
            other.levels[0][0] = other.levels[0][1];
            Buffer changed;
            render::TextureImage different;
            CHECK(encodeImage(other, changed) && decodeImage(changed, different));
            CHECK(store.createPrepared(std::move(different)) != id);
            store.finishImport();
            store.prepareUploads(allow);
            CHECK(store.get(id)->compact && store.get(id)->compact->stride == stride);
            CHECK(store.get(id)->levels[0].empty() == (stride != 4));
        }
        if (stride != 4) {
            std::vector<uint32_t> flat;
            for (const auto& mip : img.levels) flat.insert(flat.end(), mip.begin(), mip.end());
            CHECK(render::ExpandCompact(*decoded.compact, 32, 16, 6) == flat);
        }
        if (stride == 1) {
            // The 1x1 mip ends in three padding bytes. Only its texel
            // participates in the palette range check.
            auto tail = b;
            tail.back() = 255;
            CHECK(decodeImage(tail, decoded));
            tail[tail.size() - 4] = 3;
            CHECK(!decodeImage(tail, decoded));
            b[20 + 3 * 4] = 3;
            CHECK(!decodeImage(b, decoded));
        }
        b[8] = 32;
        CHECK(!decodeImage(b, decoded));
        img.levels.back().clear();
        CHECK(!encodeImage(img, b));
    }
}

// A level can mix source-only slots, inline chains and shared offsets.
// Never publish a texture until both the record and its payload pass.
void levelImages() {
    namespace fs = std::filesystem;
    const auto dir = fs::temp_directory_path() / ("fsw-images-" + std::to_string(std::random_device{}()));
    if (!fs::create_directory(dir)) {
        CHECK(false);
        return;
    }
    const auto file = dir / "level.fswl", shared = dir / "images.fswl";
    const Buffer pak{1, 2, 3};
    render::TextureImage img;
    img.width = img.height = 256;
    img.levels.emplace_back(256 * 256, 0x80000000);
    img.levels.emplace_back(128 * 128, 0x80000001);
    Buffer chain;
    CHECK(encodeImage(img, chain));
    auto ref = chain;
    {
        std::fstream out(shared, std::ios::binary | std::ios::out | std::ios::in | std::ios::trunc);
        ImageBank bank(out);
        CHECK(bank.share(ref) && ref.size() == sizeof(ImageRef) && bank.verify());
    }
    auto write = [&](const Buffer& slot) {
        std::ofstream out(file, std::ios::binary);
        Writer writer(out, identify(pak));
        CHECK(writer.append(Section::Image, 0, slot));
        CHECK(writer.append(Section::Image, 1, chain));
        CHECK(writer.append(Section::Image, 2, ref));
        CHECK(writer.finish());
    };
    auto damage = [](const fs::path& path, size_t at) {
        std::fstream io(path, std::ios::binary | std::ios::in | std::ios::out);
        const int c = io.seekg(at).get();
        CHECK(c != EOF && io.seekp(at).put(char(c ^ 1)));
    };
    auto& store = render::Textures();
    const auto start = store.residentBytes();
    auto check = [&](int last) {
        Level level;
        CHECK(level.open(file, pak));
        uint32_t a = 0, b = 0, skipped = 0;
        CHECK(!level.texture(0, skipped) && !skipped);
        CHECK(level.texture(1, a) == (last >= 1));
        CHECK(level.texture(2, b) == (last == 2));
        if (last == 2) CHECK(a && a == b && level.complete());
        if (last < 2) CHECK(!b && !level.complete());
        if (last < 1) CHECK(!a && store.residentBytes() == start);
        store.destroy(a);
        store.destroy(b);
        CHECK(store.residentBytes() == start);
    };
    write({1});  // Invalid source marker, even with a valid checksum.
    check(0);
    write({0});
    check(2);
    damage(file, 24 + chain.size());  // Last byte of the inline mip chain.
    check(0);
    write({0});
    damage(file, 24 + 1 + chain.size());  // Shared reference.
    check(1);
    write({0});
    damage(shared, chain.size() - 1);
    check(1);
    fs::remove(shared);
    fs::remove(file);
    fs::remove(dir);
}

void geometry() {
    for (unsigned n : {5u, 65537u}) {
        scene::MeshGeometry g, d;
        scene::MeshColours c, colour;
        g.skinned = n > 5;
        g.vertices.resize(n);
        c.rgba.resize(n);
        for (unsigned i = 0; i < n; ++i) {
            auto& v = g.vertices[i];
            v.pos[0] = float(i);
            v.uv[2] = -0.f;
            if (g.skinned) {
                v.flags = 3 << 8;
                v.bones[2] = 11;
                v.weights[0] = .132f;
            }
            c.rgba[i] = i;
        }
        g.indices = {n-1, 0, 1, 1, 0, 2};
        g.runs = {{0, 3, false}, {3, 3, true}};
        Buffer bytes;
        CHECK(encodeMesh(g, c, bytes));
        CHECK(decodeMesh(bytes, d, colour));
        CHECK(d.skinned == g.skinned && d.vertices.size() == n && d.indices.front() == 0);
        CHECK(d.runs.size() == 2 && !d.runs[0].culled && d.runs[1].culled && d.runs[1].first == 3);
        for (size_t i = 0; i < g.indices.size(); ++i) {
            CHECK(!std::memcmp(&g.vertices[g.indices[i]], &d.vertices[d.indices[i]], sizeof(render::MeshVertex)));
            CHECK(c.rgba[g.indices[i]] == colour.rgba[d.indices[i]]);
        }
        if (n == 5) checkSizes(bytes, [&](Bytes in) { return decodeMesh(in, d, colour); });
        bytes.back() = 0xff;
        CHECK(!decodeMesh(bytes, d, colour));
        g.indices.back() = n;
        CHECK(!encodeMesh(g, c, bytes));
    }
    scene::ShadowVolumeGeometry g, result;
    g.vertices.resize(3);
    g.boneCount = 1;
    g.faces.push_back({2, 0, 1});
    g.triangles.push_back({{0, 1, 2}, {0, 0, 0}});
    Buffer bytes;
    CHECK(encodeShadow(g, bytes));
    checkSizes(bytes, [&](Bytes in) { return decodeShadow(in, result); });
    CHECK(result.faces[0].p == 2 && result.triangles[0].v[1] == 1);
    bytes.back() = 1;
    CHECK(!decodeShadow(bytes, result));
    g.vertices[0].bones[0] = 1;
    CHECK(!encodeShadow(g, bytes));
}
}  // namespace

int main() {
    container();
    handheld();
    sharing();
    verification();
    images();
    levelImages();
    geometry();
    return failures != 0;
}
