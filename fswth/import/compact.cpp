// A level pak ready to be used in place: the system block without the parts the prepared level keeps elsewhere, and its
// clips unpacked (fswth/prepared/level.h).
#include <algorithm>
#include <cstddef>
#include <functional>

#include "import/animation.h"
#include "import/wld.h"
#include "interface/crc.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
void Put(std::vector<uint8_t>& b, size_t at, uint32_t v) { std::memcpy(&b[at], &v, 4); }
constexpr uint32_t kAlign = 16;
uint32_t Align(uint64_t v, uint32_t to) { return uint32_t((v + to - 1) & ~uint64_t(to - 1)); }
}  // namespace

bool WldPak::compact(std::string* error, Bytes trees) {
    auto fail = [&](std::string what) {
        if (error) *error = std::move(what);
        return false;
    };
    if (m_compact) return fail("the pak is compact already");
    std::vector<uint8_t> sys = m_sys, tail;
    std::vector<bool> pointer = m_pointer;

    // The clips first, behind the block: a set with a block of its own as one again, the others where their records are.
    struct Range { uint32_t from, to; };
    std::vector<Range> drop;
    auto cut = [&](uint64_t at, uint64_t size) {
        const uint64_t from = Align(uint32_t(std::min<uint64_t>(at, m_sys.size())), kAlign);
        const uint64_t to = std::min<uint64_t>(at + size, m_sys.size()) & ~uint64_t(kAlign - 1);
        if (to > from) drop.push_back({uint32_t(from), uint32_t(to)});
    };
    auto align = [&] { sys.resize(Align(uint32_t(sys.size()), kAlign)); };
    auto append = [&](Bytes b) { sys.insert(sys.end(), b.begin(), b.end()); };
    for (uint32_t i = 0; i < count(ANIMATION_SET); ++i) {
        const size_t record = m_tables[ANIMATION_SET].offset + size_t(i) * m_tables[ANIMATION_SET].size;
        AnimationSetFile file;
        std::string what;
        if (!file.read(*this, i, &what)) return fail("animation set " + std::to_string(i) + ": " + what);
        const uint32_t block = U32(m_sys, record + offsetof(AnimationSet, _Data));
        size_t clips = U32(m_sys, record + offsetof(AnimationSet, _pAnimations));
        align();
        if (block) {
            const size_t head = 16 + file.bones.size() * sizeof(CAnimBone);
            size_t used = 0;
            AnimationSetFile again;
            if (!again.read(Bytes(m_sys).subspan(block), &used, &what)) return fail(what);
            Put(sys, record + offsetof(AnimationSet, _Data), uint32_t(sys.size()));
            clips = sys.size() + head;
            append(Bytes(m_sys).subspan(block, head + file.clips.size() * sizeof(CAnimation)));
            cut(block, used);
        }
        for (size_t k = 0; k < file.clips.size(); ++k) {
            const auto& clip = file.clips[k];
            const size_t at = clips + k * sizeof(CAnimation), data = sys.size();
            // The data of a block's clips follow each other without gaps; its records are 4-byte aligned.
            const uint32_t size = Align(clip.unpackedSize, 4);
            sys.resize(data + size);
            if (!UnpackClipData(clip, std::span(sys).subspan(data, clip.unpackedSize), &what))
                return fail("animation set " + std::to_string(i) + ", clip " + std::to_string(k) + ": " + what);
            sys[at + offsetof(CAnimation, _Flags)] &= 0x40;
            Put(sys, at + offsetof(CAnimation, _PackedSize), size);
            if (block) continue;
            Put(sys, at + offsetof(CAnimation, _pUnpacked), 0);  // (the PC's name their data here too)
            pointer[at + offsetof(CAnimation, _pUnpacked)] = false;
            const size_t field = at + offsetof(CAnimation, _pPacked);
            if (!clip.interleaved) cut(U32(m_sys, field), clip.packedSize);
            Put(sys, field, uint32_t(data));
            pointer[field] = true;
        }
    }

    // What the GPU gets, and the files only loading reads
    // (the PC's indices are in the physical block; the system block has a filler for most of them)
    for (uint32_t i = 0; i < count(INDEX_BUFFER); ++i) {
        const uint32_t at = U32(record(INDEX_BUFFER, i), 0), size = U32(record(INDEX_BUFFER, i), 4) * 2;
        const Bytes list = this->at(at, size);
        size_t k = 0;
        while (m_pc && k + 2 <= list.size() && U16(list, k) == 0x0777) k += 2;
        if (!list.empty() && (!m_pc || k == list.size())) cut(at, size);
    }
    for (TObjType type : {INDEX_BUFFER, VERTEX_BUFFER, RENDER_COOKIE, TEXTURE}) cut(table(type), uint64_t(count(type)) * stride(type));
    for (const auto& [at, size] : m_unused) cut(at, size);
    // (a file that was put in place of the pak's lies elsewhere)
    auto inside = [&](Bytes b) { return std::greater_equal<>()(b.data(), m_sys.data()) && std::less<>()(b.data(), m_sys.data() + m_sys.size()); };
    for (const auto& f : m_temp)
        if (inside(f.data)) cut(uint64_t(f.data.data() - m_sys.data()), f.data.size());
    std::vector<uint32_t> added(m_mem.size());
    for (size_t i = 0; i < m_mem.size(); ++i)
        if (!m_mem[i].data.empty() && !inside(m_mem[i].data)) {
            align();
            added[i] = uint32_t(sys.size());
            append(m_mem[i].data);
        }
    pointer.resize(sys.size());
    std::sort(drop.begin(), drop.end(), [](const Range& a, const Range& b) { return a.from < b.from; });
    std::vector<Range> gaps;
    for (const auto& r : drop) {
        if (!gaps.empty() && r.from <= gaps.back().to) gaps.back().to = std::max(gaps.back().to, r.to);
        else gaps.push_back(r);
    }
    // Where an offset ends up; ~0: in a part that is gone
    std::vector<uint32_t> before(gaps.size() + 1);
    for (size_t i = 0; i < gaps.size(); ++i) before[i + 1] = before[i] + gaps[i].to - gaps[i].from;
    auto moved = [&](uint32_t at) {
        const size_t i = size_t(std::upper_bound(gaps.begin(), gaps.end(), at, [](uint32_t a, const Range& r) { return a < r.from; }) - gaps.begin());
        return i && at < gaps[i - 1].to ? ~0u : at - before[i];
    };
    // What the edges of the tables that go keep of them is nobody's
    for (TObjType type : {INDEX_BUFFER, VERTEX_BUFFER, RENDER_COOKIE, TEXTURE})
        std::fill_n(pointer.begin() + table(type), size_t(count(type)) * stride(type), false);
    // Only these may point there: a descriptor to its cookie, a surface to its texels, the list of the temporary files
    auto field = [&](TObjType type, uint32_t at, uint32_t offset) {
        const auto& t = m_tables[type];
        return t.count && at >= t.offset && at < t.offset + t.count * t.size && (at - t.offset) % t.size == offset;
    };
    std::vector<uint32_t> fileFields;
    for (uint32_t i = 0, n = m_tempAt ? U32(m_sys, m_tempAt) : 0; i < n; ++i) fileFields.push_back(m_tempAt + 4 + i * 12 + 8);
    for (uint32_t at = 0; at + 4 <= sys.size(); ++at) {
        if (!pointer[at] || (at < m_sys.size() && moved(at) == ~0u)) continue;
        const uint32_t to = U32(sys, at);
        uint32_t now = moved(to);
        if (now == ~0u) {
            if (!field(ZERO_RENDER_DESCRIPTOR, at, 0x28) && !field(SURFACE, at, 0x5c) && !field(SURFACE, at, 0x60) &&
                !field(ANIMATION_SET, at, offsetof(AnimationSet, _Data)) && !std::binary_search(fileFields.begin(), fileFields.end(), at))
                return fail("the pointer at " + std::to_string(at) + " leads into a part that is left out");
            now = 0;
        }
        Put(sys, at, now);
    }

    std::vector<uint8_t> out;
    std::vector<bool> outPointer;
    uint32_t from = 0;
    auto keep = [&](uint32_t to) {
        out.insert(out.end(), sys.begin() + from, sys.begin() + to);
        outPointer.insert(outPointer.end(), pointer.begin() + from, pointer.begin() + to);
    };
    for (const auto& r : gaps) keep(r.from), from = r.to;
    keep(uint32_t(sys.size()));

    // The game has trees of its own over the collision
    std::erase_if(m_temp, [](const File& f) { return f.crc == CalcLowerCRC("level.mopp") || f.crc == CalcLowerCRC("havok_temp"); });
    if (!trees.empty()) m_temp.push_back({CalcLowerCRC("level.mopp"), trees});
    std::vector<std::pair<uint32_t, uint32_t>> temp;  // size, place in the tail
    for (const auto& f : m_temp) {
        temp.push_back({uint32_t(f.data.size()), uint32_t(tail.size())});
        tail.insert(tail.end(), f.data.begin(), f.data.end());
        tail.resize(Align(uint32_t(tail.size()), kAlign));
    }
    auto place = [&](Bytes b) { return b.empty() ? Bytes{} : Bytes(out).subspan(moved(uint32_t(b.data() - m_sys.data())), b.size()); };
    for (size_t i = 0; i < m_mem.size(); ++i)
        m_mem[i].data = added[i] ? Bytes(out).subspan(moved(added[i]), m_mem[i].data.size()) : place(m_mem[i].data);
    std::vector<std::string_view> names;
    for (auto n : m_names) {
        const Bytes b = place({reinterpret_cast<const uint8_t*>(n.data()), n.size()});
        names.emplace_back(reinterpret_cast<const char*>(b.data()), b.size());
    }
    m_names = std::move(names);
    m_havok = place(m_havok);
    m_dsp = place(m_dsp);
    for (TObjType type : {INDEX_BUFFER, VERTEX_BUFFER, RENDER_COOKIE, TEXTURE}) m_tables[type] = {};
    m_lightTable = m_tables[ZERO_RENDER_DESCRIPTOR].offset;
    for (auto& t : m_tables)
        if (t.count) t.offset = moved(t.offset);
    for (uint32_t* at : {&m_vo, &m_movie, &m_ui, &m_tempAt}) *at = *at ? moved(*at) : 0;
    m_sys = std::move(out);  // the views above stay valid
    m_pointer = std::move(outPointer);
    m_tail = std::move(tail);
    for (size_t i = 0; i < m_temp.size(); ++i) m_temp[i].data = Bytes(m_tail).subspan(temp[i].second, temp[i].first);
    m_phys = {};
    m_unused = {};
    m_geometry = {};
    m_compact = true;
    return true;
}

namespace {
struct Head {
    struct Table { uint32_t size, offset, count; };
    std::array<Table, OBJ_TYPE_COUNT> tables;
    WldLight light;
    uint32_t crc, vo, movie, ui, lightTable, sys, tail, mem, temp, names, common;
};
struct Part { uint32_t crc, at, size; };
template <class T> void Add(std::vector<uint8_t>& out, const T& v) {
    const auto* p = reinterpret_cast<const uint8_t*>(&v);
    out.insert(out.end(), p, p + sizeof v);
}
}  // namespace

bool WldPak::save(std::vector<uint8_t>& out) const {
    if (!m_compact) return false;
    Head h{};
    for (size_t i = 0; i < h.tables.size(); ++i) h.tables[i] = {m_tables[i].size, m_tables[i].offset, m_tables[i].count};
    h.light = m_light;
    h.crc = m_crc, h.vo = m_vo, h.movie = m_movie, h.ui = m_ui, h.lightTable = m_lightTable;
    h.sys = uint32_t(m_sys.size()), h.tail = uint32_t(m_tail.size());
    h.mem = uint32_t(m_mem.size()), h.temp = uint32_t(m_temp.size()), h.names = uint32_t(m_names.size()), h.common = uint32_t(m_common.size());
    Add(out, h);
    auto part = [&](uint32_t crc, const void* data, size_t size, const std::vector<uint8_t>& block) {
        Add(out, Part{crc, size ? uint32_t(static_cast<const uint8_t*>(data) - block.data()) : 0, uint32_t(size)});
    };
    part(0, m_havok.data(), m_havok.size(), m_sys);
    part(0, m_dsp.data(), m_dsp.size(), m_sys);
    for (const auto& f : m_mem) part(f.crc, f.data.data(), f.data.size(), m_sys);
    for (const auto& f : m_temp) part(f.crc, f.data.data(), f.data.size(), m_tail);
    for (auto n : m_names) part(0, n.data(), n.size(), m_sys);
    for (const uint32_t object : m_common) Add(out, object);
    return true;
}

bool WldPak::restore(Bytes head, std::vector<uint8_t> sys, std::vector<uint8_t> tail, std::string* error) {
    *this = {};
    auto fail = [&](const char* what) {
        *this = {};
        if (error) *error = what;
        return false;
    };
    Head h;
    if (head.size() < sizeof h) return fail("a prepared level that is cut off");
    std::memcpy(&h, head.data(), sizeof h);
    if (h.sys != sys.size() || h.tail != tail.size() ||
        head.size() != sizeof h + (uint64_t(2) + h.mem + h.temp + h.names) * sizeof(Part) + uint64_t(h.common) * 4) return fail("a prepared level of another size");
    m_sys = std::move(sys), m_tail = std::move(tail);
    for (size_t i = 0; i < h.tables.size(); ++i) {
        m_tables[i] = {h.tables[i].size, h.tables[i].offset, h.tables[i].count};
        if (m_tables[i].count && !Fits(m_sys, m_tables[i].offset, uint64_t(m_tables[i].count) * m_tables[i].size))
            return fail("a prepared level with a table outside its block");
    }
    if (h.vo >= m_sys.size() || h.movie >= m_sys.size() || h.ui >= m_sys.size()) return fail("a prepared level without its texts");
    m_light = h.light;
    m_crc = h.crc, m_vo = h.vo, m_movie = h.movie, m_ui = h.ui, m_lightTable = h.lightTable;
    size_t at = sizeof h;
    bool good = true;
    auto part = [&](const std::vector<uint8_t>& block, uint32_t* crc = nullptr) {
        Part p;
        std::memcpy(&p, &head[at], sizeof p);
        at += sizeof p;
        if (crc) *crc = p.crc;
        if (!Fits(block, p.at, p.size)) return good = false, Bytes{};
        return Bytes(block).subspan(p.at, p.size);
    };
    m_havok = part(m_sys);
    m_dsp = part(m_sys);
    for (uint32_t i = 0; i < h.mem; ++i) { File f; f.data = part(m_sys, &f.crc); m_mem.push_back(f); }
    for (uint32_t i = 0; i < h.temp; ++i) { File f; f.data = part(m_tail, &f.crc); m_temp.push_back(f); }
    for (uint32_t i = 0; i < h.names; ++i) {
        const Bytes b = part(m_sys);
        m_names.emplace_back(reinterpret_cast<const char*>(b.data()), b.size());
    }
    m_common.resize(h.common);
    if (h.common) std::memcpy(m_common.data(), &head[at], size_t(h.common) * 4);
    if (!good) return fail("a prepared level with a part outside its block");
    m_compact = true;
    return true;
}
}  // namespace fswth::import
