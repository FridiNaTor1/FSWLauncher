#include "import/corrections.h"

#ifndef __vita__  // (the launcher makes its levels)
#include <zlib.h>
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <set>
#include <unordered_map>

#include "import/xbox/bytes.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
static_assert(std::endian::native == std::endian::little);
constexpr uint32_t kMagic = 0x32435354;  // "TSC2"
constexpr uint32_t kMostBytes = 64u << 20;
constexpr int kMostTurns = 8;
constexpr size_t kClipHead = 24;  // SimPart::Clips: before the clip's own data

uint16_t Fold(uint16_t v) { return uint16_t(v << 1 ^ (v & 0x8000 ? 0xffff : 0)); }
uint16_t Unfold(uint16_t v) { return uint16_t(v >> 1 ^ (v & 1 ? 0xffff : 0)); }
std::vector<uint16_t> Halves(const std::vector<uint8_t>& data) {
    std::vector<uint16_t> out((data.size() + 1) / 2);
    std::memcpy(out.data(), data.data(), data.size());
    return out;
}

struct Track { size_t at, rotations, positions; };
// The tracks of a clip's unit; empty when it has none
std::vector<Track> Tracks(const std::vector<uint8_t>& clip) {
    std::vector<Track> out;
    const Bytes b = clip.size() > kClipHead ? Bytes(clip).subspan(kClipHead) : Bytes{};
    const uint32_t count = U32(b, 4);
    if (!Fits(b, 12, (uint64_t(count) + 1) * 4)) return out;
    for (uint32_t t = 0; t < count; ++t) {
        const size_t at = U32(b, 12 + 4 * size_t(t));
        if (!Fits(b, at, 8) || !Fits(b, at, 8 + size_t(U16(b, at)) * 8 + size_t(U16(b, at + 2)) * 6)) return {};
        out.push_back({at, U16(b, at), U16(b, at + 2)});
    }
    return out;
}

// Keys at `count` even steps through the ones there are: a curve through four of them (Catmull and Rom's)
void Resample(const int16_t* from, size_t have, size_t parts, int16_t* to, size_t count) {
    if (!have) return;
    const auto key = [&](int64_t i, size_t p) { return int64_t(from[size_t(std::clamp<int64_t>(i, 0, int64_t(have) - 1)) * parts + p]); };
    for (size_t k = 0; k < count; ++k) {
        // in whole numbers, so that it is the same on every machine: 1/64 of the way between two keys
        const int64_t step = count > 1 ? int64_t(k) * int64_t(have - 1) * 64 / int64_t(count - 1) : 0, i = step / 64, f = step % 64;
        for (size_t p = 0; p < parts; ++p) {
            const int64_t a = key(i - 1, p), b = key(i, p), c = key(i + 1, p), d = key(i + 2, p);
            const int64_t v = ((2 * b * 64 + (c - a) * f) * 64 + (2 * a - 5 * b + 4 * c - d) * f * f) * 64 + (3 * b - a - 3 * c + d) * f * f * f;
            to[k * parts + p] = int16_t(std::clamp<int64_t>((v + (int64_t(1) << 18)) >> 19, -32768, 32767));
        }
    }
}
// The clip with so many keys, laid out as the exporter does: the tracks one after the other, then the events
std::vector<uint8_t> Stretch(const std::vector<uint8_t>& clip, const std::vector<uint16_t>& keys) {
    const auto tracks = Tracks(clip);
    if (keys.empty() || keys.size() != tracks.size() * 2) return clip;
    const Bytes b = Bytes(clip).subspan(kClipHead);
    const uint32_t events = U32(b, 8), eventsAt = U32(b, 12 + 4 * tracks.size());
    std::vector<uint8_t> out(kClipHead + 12 + 4 * (tracks.size() + 1));
    std::copy_n(clip.begin(), kClipHead + 12, out.begin());
    const auto put = [&](size_t at, uint32_t v) { std::memcpy(&out[kClipHead + at], &v, 4); };
    for (size_t t = 0; t < tracks.size(); ++t) {
        const size_t at = out.size() - kClipHead, rotations = keys[2 * t], positions = keys[2 * t + 1];
        put(12 + 4 * t, uint32_t(at));
        std::vector<int16_t> had((tracks[t].rotations * 4 + tracks[t].positions * 3)), made(rotations * 4 + positions * 3);
        if (!had.empty()) std::memcpy(had.data(), &b[tracks[t].at + 8], had.size() * 2);
        const auto part = [&](size_t from, size_t have, size_t parts, size_t to, size_t count) {
            if (have == count) std::copy_n(had.begin() + ptrdiff_t(from), count * parts, made.begin() + ptrdiff_t(to));
            else Resample(had.data() + from, have, parts, made.data() + to, count);
        };
        part(0, tracks[t].rotations, 4, 0, rotations);
        part(tracks[t].rotations * 4, tracks[t].positions, 3, rotations * 4, positions);
        out.resize(out.size() + 8 + (made.size() * 2 + 3) / 4 * 4);
        uint8_t* to = &out[kClipHead + at];
        std::memcpy(to, &keys[2 * t], 4);
        std::memcpy(to + 4, &b[tracks[t].at + 4], 4);
        if (!made.empty()) std::memcpy(to + 8, made.data(), made.size() * 2);
    }
    put(12 + 4 * tracks.size(), uint32_t(out.size() - kClipHead));
    if (events && Fits(b, eventsAt, uint64_t(events) * 12)) out.insert(out.end(), b.begin() + eventsAt, b.begin() + ptrdiff_t(eventsAt + size_t(events) * 12));
    put(0, uint32_t(out.size() - kClipHead));
    return out;
}

// ---- The file: numbers as bytes of seven bits, 16-bit words as two rows of bytes
struct Out {
    std::vector<uint8_t> bytes;
    void number(uint64_t v) {
        for (; v >= 128; v >>= 7) bytes.push_back(uint8_t(v | 128));
        bytes.push_back(uint8_t(v));
    }
    void words(const std::vector<uint16_t>& v) {
        for (const uint16_t w : v) bytes.push_back(uint8_t(w));
        for (const uint16_t w : v) bytes.push_back(uint8_t(w >> 8));
    }
};
struct In {
    std::span<const uint8_t> bytes;
    bool good = true;
    uint64_t number() {
        uint64_t v = 0;
        for (int shift = 0; shift < 70; shift += 7) {
            if (bytes.empty()) break;
            const uint8_t b = bytes.front();
            bytes = bytes.subspan(1);
            v |= uint64_t(b & 127) << shift;
            if (b < 128) return v;
        }
        return good = false, 0;
    }
    size_t count(size_t unit = 1) {  // of things that take so many bytes each
        const uint64_t n = number();
        if (n > kMostBytes || n * unit > bytes.size() + uint64_t(kMostBytes) * (unit == 0)) return good = false, 0;
        return size_t(n);
    }
    std::vector<uint16_t> words(size_t n) {
        std::vector<uint16_t> v(n);
        if (n * 2 > bytes.size()) return good = false, v;
        for (size_t i = 0; i < n; ++i) v[i] = uint16_t(bytes[i] | bytes[n + i] << 8);
        bytes = bytes.subspan(n * 2);
        return v;
    }
};
std::vector<uint8_t> NamesData(const std::vector<SimUnit>& units) {
    std::vector<uint8_t> out;
    for (const SimUnit& u : units)
        for (const uint32_t v : {uint32_t(u.part), u.set, u.name}) out.insert(out.end(), reinterpret_cast<const uint8_t*>(&v), reinterpret_cast<const uint8_t*>(&v) + 4);
    return out;
}
}  // namespace

Corrections::Entry Corrections::make(SimPart part, std::vector<uint8_t> own, const std::vector<uint8_t>& common) {
    Entry e;
    e.part = part, e.size = uint32_t(common.size());
    if (const auto a = Tracks(own), b = Tracks(common); part == SimPart::Clips && !a.empty() && a.size() == b.size()) {
        for (const Track& t : b) e.keys.push_back(uint16_t(t.rotations)), e.keys.push_back(uint16_t(t.positions));
        own = Stretch(own, e.keys);
    }
    const auto from = Halves(own), to = Halves(common);
    // Steps of a word (two halves). Equal places are found by three words in a row, then followed for as long as at least
    // half of the words are the same.
    constexpr size_t kRun = 6;
    const auto mark = [](const uint16_t* p) {
        uint64_t h = 0;
        for (size_t i = 0; i < kRun; ++i) h = (h ^ p[i]) * 0x9e3779b97f4a7c15, h ^= h >> 32;
        return h;
    };
    std::unordered_map<uint64_t, std::vector<uint32_t>> places;
    for (size_t i = 0; i + kRun <= from.size(); i += 2)
        if (auto& list = places[mark(&from[i])]; list.size() < 64) list.push_back(uint32_t(i));
    const auto follow = [&](size_t at, size_t base) {  // the length that gains the most
        size_t best = 0;
        int score = 0, most = 0;
        for (size_t k = 0; at + k + 1 < to.size() && base + k + 1 < from.size(); k += 2) {
            score += to[at + k] == from[base + k] && to[at + k + 1] == from[base + k + 1] ? 1 : -1;
            if (score > most) most = score, best = k + 2;
            if (score < most - 24) break;
        }
        return std::pair(best, most);
    };
    size_t at = 0, plain = 0, base = 0;
    while (at < to.size()) {
        std::pair<size_t, int> best = follow(at, base);
        size_t place = base;
        if (best.second < 24 && at + kRun <= to.size())
            if (const auto it = places.find(mark(&to[at])); it != places.end())
                for (const uint32_t p : it->second)
                    if (const auto found = follow(at, p); found.second > best.second) best = found, place = p;
        if (best.second < (place == base ? 1 : 4)) {
            at += 2;
            continue;
        }
        const size_t from0 = std::min(plain, to.size());
        e.plain.insert(e.plain.end(), to.begin() + ptrdiff_t(from0), to.begin() + ptrdiff_t(at));
        const int32_t way = int32_t(int64_t(place) - int64_t(base)) / 2;
        e.steps.insert(e.steps.end(), {uint32_t((at - from0) / 2), uint32_t(best.first / 2), uint32_t(way) << 1 ^ uint32_t(way >> 31)});
        for (size_t k = 0; k < best.first; ++k) e.differences.push_back(Fold(uint16_t(to[at + k] - from[place + k])));
        at += best.first, plain = at, base = place + best.first;
    }
    if (plain < to.size()) e.plain.insert(e.plain.end(), to.begin() + ptrdiff_t(plain), to.end());
    return e;
}

// About how many bytes it takes in the file
size_t Corrections::weight(const Entry& e) {
    Out out;
    for (const uint32_t v : e.steps) out.number(v);
    out.words(e.keys), out.words(e.differences), out.words(e.plain);
#ifndef __vita__
    uLongf size = compressBound(uLong(out.bytes.size()));
    std::vector<uint8_t> packed(size);
    compress2(packed.data(), &size, out.bytes.data(), uLong(out.bytes.size()), 6);
    return size;
#else
    return out.bytes.size();
#endif
}

std::vector<uint8_t> Corrections::apply(const Entry& e, std::vector<uint8_t> own) {
    if (!e.keys.empty()) own = Stretch(own, e.keys);
    const auto from = Halves(own);
    std::vector<uint16_t> to;
    to.reserve((e.size + 1) / 2);
    size_t plain = 0, difference = 0;
    int64_t base = 0;
    for (size_t s = 0; s + 2 < e.steps.size(); s += 3) {
        const size_t fresh = size_t(e.steps[s]) * 2, same = size_t(e.steps[s + 1]) * 2;
        base += int64_t(int32_t(e.steps[s + 2] >> 1 ^ (0 - (e.steps[s + 2] & 1)))) * 2;
        if (fresh > e.plain.size() - plain || same > e.differences.size() - difference || base < 0 || uint64_t(base) + same > from.size()) return {};
        to.insert(to.end(), e.plain.begin() + ptrdiff_t(plain), e.plain.begin() + ptrdiff_t(plain + fresh));
        for (size_t k = 0; k < same; ++k) to.push_back(uint16_t(from[size_t(base) + k] + Unfold(e.differences[difference + k])));
        plain += fresh, difference += same, base += int64_t(same);
    }
    to.insert(to.end(), e.plain.begin() + ptrdiff_t(plain), e.plain.end());
    if (to.size() != (size_t(e.size) + 1) / 2) return {};
    std::vector<uint8_t> out(e.size);
    std::memcpy(out.data(), to.data(), e.size);
    return out;
}

bool Corrections::change(uint32_t level, const SimUnit& own, std::vector<uint8_t>& out) const {
    SimUnit unit = own;
    for (int turn = 0; turn < kMostTurns; ++turn) {
        const uint64_t number = unit.number();
        auto it = m_changed.find(inLevel(level, number));
        if (it == m_changed.end()) it = m_changed.find(number);
        if (it == m_changed.end()) return false;
        unit.data = apply(it->second, std::move(unit.data));
        if (unit.data.empty()) return false;
        if (!it->second.more) return out = std::move(unit.data), true;
    }
    return false;
}

bool Corrections::names(uint32_t level, const std::vector<SimUnit>& own, std::vector<SimKey>& out) const {
    std::vector<uint8_t> data;
    if (!change(level, {SimPart::Count, level, 0, NamesData(own)}, data)) return false;
    out.clear();
    for (size_t at = 0; at + 12 <= data.size(); at += 12) out.push_back({SimPart(U32(data, at)), U32(data, at + 4), U32(data, at + 8)});
    return true;
}

bool Corrections::hasScenes() const {
    return std::ranges::any_of(m_changed, [](const auto& e) { return e.second.part == SimPart::Scenes; });
}

namespace {
constexpr SimKey kPlaces{SimPart::Count, 0, 0};  // no unit has this one: a level's own number is mixed into it
}
std::vector<ScenePlace> Corrections::places(uint32_t level) const {
    std::vector<ScenePlace> out;
    if (const auto it = m_added.find(inLevel(level, kPlaces)); it != m_added.end())
        for (size_t at = 0; at + 8 <= it->second.size(); at += 8) out.push_back({U32(it->second, at), U32(it->second, at + 4)});
    return out;
}
void Corrections::addPlaces(uint32_t level, const std::vector<ScenePlace>& places) {
    if (places.empty()) return;
    const auto* bytes = reinterpret_cast<const uint8_t*>(places.data());
    m_added[inLevel(level, kPlaces)].assign(bytes, bytes + places.size() * sizeof(ScenePlace));
}

const std::vector<uint8_t>* Corrections::added(uint32_t level, const SimKey& key) const {
    auto it = m_added.find(inLevel(level, key));
    if (it == m_added.end()) it = m_added.find(key);
    return it == m_added.end() ? nullptr : &it->second;
}

bool Corrections::add(uint32_t level, const std::vector<SimUnit>& own, const std::vector<SimUnit>& common) {
    std::map<SimKey, const SimUnit*> mine;
    std::set<SimKey> named;
    const auto want = [&](const SimUnit& from, const std::vector<uint8_t>& to) {
        auto& list = m_wanted[from.number()];
        if (std::ranges::none_of(list, [&](const Wanted& w) { return w.level == level && w.common == to; })) list.push_back({level, KeyOf(from), m_order++, from.data, to});
    };
    for (const SimUnit& u : own)
        if (!mine.emplace(KeyOf(u), &u).second) return false;
    for (const SimUnit& u : common) {
        if (!named.insert(KeyOf(u)).second) return false;
        const auto it = mine.find(KeyOf(u));
        if (it == mine.end()) m_missing[KeyOf(u)][level] = u.data;
        else want(*it->second, u.data);
    }
    want({SimPart::Count, level, 0, NamesData(own)}, NamesData(common));
    return true;
}

void Corrections::finish() {
    // The releases for one machine are more like each other than like the common one: what a later copy has becomes an
    // earlier one's, if that takes less, and then the common one.
    struct Job { uint64_t number; bool one; const Wanted* w; };
    std::vector<Job> jobs;
    for (const auto& [number, list] : m_wanted) {
        const bool one = std::ranges::all_of(list, [&](const Wanted& w) { return w.common == list[0].common; });
        for (const Wanted& w : list) {
            if (w.common != w.own) jobs.push_back({one ? number : inLevel(w.level, number), one, &w});
            if (one) break;
        }
    }
    std::ranges::sort(jobs, {}, [](const Job& j) { return j.w->order; });
    struct Done { const Job* job; int turns; };
    std::map<SimKey, std::vector<Done>> done;
    for (const Job& j : jobs) {
        const Wanted& w = *j.w;
        const SimPart part = std::get<0>(w.key);
        Entry best = make(part, w.own, w.common);
        size_t least = weight(best);
        int turns = 1;
        for (const Done& d : done[w.key]) {
            if (d.job->w->common != w.common || !(d.job->one || (!j.one && d.job->w->level == w.level)) || d.turns + 1 > kMostTurns) continue;
            Entry e = make(part, w.own, d.job->w->own);
            e.more = true;
            if (const size_t size = weight(e); size < least) best = std::move(e), least = size, turns = d.turns + 1;
        }
        m_changed.emplace(j.number, std::move(best));
        done[w.key].push_back({&j, turns});
    }
    for (const auto& [key, levels] : m_missing) {
        const bool one = std::ranges::all_of(levels, [&](const auto& l) { return l.second == levels.begin()->second; });
        for (const auto& [level, data] : levels) m_added.emplace(one ? key : inLevel(level, key), data);
    }
    m_wanted.clear(), m_missing.clear();
}

std::map<SimPart, Corrections::Sizes> Corrections::sizes() const {
    std::map<SimPart, Sizes> out;
    for (const auto& [number, e] : m_changed) {
        Sizes& s = out[e.part];
        ++s.entries, s.control += e.steps.size(), s.differences += e.differences.size() * 2, s.plain += e.plain.size() * 2;
    }
    return out;
}

// {magic, size}, then a zlib stream: the counts; by part the entries' numbers, sizes and steps, all their differences,
// all their plain words; the added units as differences to the one before
std::vector<uint8_t> Corrections::save() const {
    Out out;
    for (uint32_t part = 0; part <= uint32_t(SimPart::Count); ++part) {
        std::vector<std::pair<uint64_t, const Entry*>> list;
        for (const auto& [number, e] : m_changed)
            if (uint32_t(e.part) == part) list.push_back({number, &e});
        out.number(list.size());
        std::vector<uint16_t> differences, plain, keys;
        for (const auto& [number, e] : list) {
            for (int i = 0; i < 8; ++i) out.bytes.push_back(uint8_t(number >> 8 * i));
            out.number(uint64_t(e->size) << 1 | e->more), out.number(e->keys.size()), out.number(e->steps.size()), out.number(e->differences.size()), out.number(e->plain.size());
            differences.insert(differences.end(), e->differences.begin(), e->differences.end());
            plain.insert(plain.end(), e->plain.begin(), e->plain.end());
            keys.insert(keys.end(), e->keys.begin(), e->keys.end());
        }
        for (const auto& [number, e] : list)
            for (const uint32_t v : e->steps) out.number(v);
        out.words(keys), out.words(differences), out.words(plain);
    }
    out.number(m_added.size());
    for (const auto& [key, data] : m_added) {
        out.number(uint32_t(std::get<0>(key))), out.number(std::get<1>(key)), out.number(std::get<2>(key)), out.number(data.size());
        out.bytes.insert(out.bytes.end(), data.begin(), data.end());
    }
    std::vector<uint8_t> file(8);
    const uint32_t head[2] = {kMagic, uint32_t(out.bytes.size())};
    std::memcpy(file.data(), head, 8);
#ifndef __vita__
    uLongf size = compressBound(uLong(out.bytes.size()));
    file.resize(8 + size);
    compress2(&file[8], &size, out.bytes.data(), uLong(out.bytes.size()), 9);
    file.resize(8 + size);
#endif
    return file;
}

bool Corrections::load(std::span<const uint8_t> file) {
    m_changed.clear(), m_added.clear();
    if (file.size() < 8 || U32(file, 0) != kMagic || U32(file, 4) > kMostBytes) return false;
    std::vector<uint8_t> raw(U32(file, 4));
    if (!Inflate(file.subspan(8), raw)) return false;
    In in{raw};
    for (uint32_t part = 0; in.good && part <= uint32_t(SimPart::Count); ++part) {
        struct Of { uint64_t number; Entry e; size_t keys, steps, differences, plain; };
        std::vector<Of> list(in.count(13));
        size_t keys = 0, differences = 0, plain = 0;
        for (Of& o : list) {
            if (in.bytes.size() < 8) return in.good = false, false;
            o.number = uint64_t(U32(in.bytes, 0)) | uint64_t(U32(in.bytes, 4)) << 32;
            in.bytes = in.bytes.subspan(8);
            o.e.part = SimPart(part);
            const uint64_t size = in.number();
            if (size >> 1 > kMostBytes) return false;
            o.e.size = uint32_t(size >> 1), o.e.more = size & 1;
            o.keys = in.count(0), o.steps = in.count(0), o.differences = in.count(0), o.plain = in.count(0);
            keys += o.keys, differences += o.differences, plain += o.plain;
        }
        for (Of& o : list)
            for (size_t i = 0; in.good && i < o.steps; ++i) o.e.steps.push_back(uint32_t(in.number()));
        if (!in.good || (uint64_t(keys) + differences + plain) * 2 > in.bytes.size()) return false;
        const auto allKeys = in.words(keys), allDifferences = in.words(differences), allPlain = in.words(plain);
        size_t k = 0, d = 0, p = 0;
        const auto cut = [](const std::vector<uint16_t>& all, size_t& at, size_t n) {
            at += n;
            return std::vector<uint16_t>(all.begin() + ptrdiff_t(at - n), all.begin() + ptrdiff_t(at));
        };
        for (Of& o : list) {
            o.e.keys = cut(allKeys, k, o.keys), o.e.differences = cut(allDifferences, d, o.differences), o.e.plain = cut(allPlain, p, o.plain);
            m_changed.emplace(o.number, std::move(o.e));
        }
    }
    for (size_t n = in.count(4); in.good && n; --n) {
        const uint32_t part = uint32_t(in.number()), set = uint32_t(in.number()), name = uint32_t(in.number());
        const size_t size = in.count();
        if (!in.good) return false;
        m_added.emplace(SimKey{SimPart(part), set, name}, std::vector<uint8_t>(in.bytes.begin(), in.bytes.begin() + ptrdiff_t(size)));
        in.bytes = in.bytes.subspan(size);
    }
    return in.good && in.bytes.empty();
}

const Corrections& BuiltInCorrections() {
    static const Corrections corrections = [] {
        Corrections c;
        const std::string_view file = CorrectionsFile();
        if (!file.empty() && !c.load({reinterpret_cast<const uint8_t*>(file.data()), file.size()})) c = {};
        return c;
    }();
    return corrections;
}
}  // namespace fswth::import
