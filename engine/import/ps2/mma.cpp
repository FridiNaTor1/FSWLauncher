#include "import/ps2/mma.h"

#include <cstring>

namespace mma {

int StreamRate(uint8_t flags) {
    if (flags & kRate12k) return 12000;
    if (flags & kRate24k) return 24000;
    if (flags & kRate48k) return 48000;
    return 12000;
}

bool Bank::Parse(const uint8_t* data, size_t size, std::string* error) {
    auto fail = [&](const char* e) {
        if (error) *error = e;
        m_words.clear();
        m_count = 0;
        return false;
    };
    if (size < 12 || std::memcmp(data, "MMA1", 4) != 0) return fail("not an MMA1 bank");
    m_words.assign((size + 3) / 4, 0);
    std::memcpy(m_words.data(), data, size);  // little-endian words, as on the PS2
    m_count = m_words[1];
    m_dataOffset = m_words[2];
    if (3 + size_t(m_count) * 2 > m_words.size()) return fail("cue directory past the end");
    return true;
}

long Bank::RecordOf(uint32_t i) const {
    if (i >= m_count) return -1;
    return long((Word(4 + 2 * i) + m_dataOffset) >> 2);
}

long Bank::Find(uint32_t crc) const {
    if (m_count == 0) return -1;
    // The original reads the directory without bounds: an index that steps outside reads the bank's header words
    // (index -1) or its records (index >= count) as directory entries and may step back. The same words are read
    // here; before the bank (index < -1) reads as 0.
    auto dirWord = [&](long i, int k) -> uint32_t {
        const long w = 3 + 2 * i + k;
        return w < 0 ? 0 : Word(size_t(w));
    };
    int n = int(m_count);
    long i = n >> 1;
    int ones = 0;
    while (dirWord(i, 0) != crc) {
        int step = n >> 2;
        if (step == 0) step = 1;
        if (step == 1 && ones++ > 7) return -1;
        n >>= 1;
        i = dirWord(i, 0) < crc ? i + step : i - step;
    }
    const long rec = long((dirWord(i, 1) + m_dataOffset) >> 2);
    return rec >= 0 && size_t(rec) < m_words.size() ? rec : -1;
}

bool Bank::ReadCue(uint32_t i, Cue* out) const { return ReadRecord(RecordOf(i), out); }

bool Bank::ReadRecord(long at, Cue* out) const {
    if (at < 0 || size_t(at) + 2 > m_words.size()) return false;
    const size_t a = size_t(at);
    *out = Cue{};
    out->crc = Word(a);
    const uint32_t v = Word(a + 1);
    if (v == 0 || v > 64 || a + 2 + size_t(v) * 6 > m_words.size()) return false;
    std::vector<uint32_t> counts(v);
    size_t listBase;
    if (v == 1) {
        counts[0] = Word(a + 8);
        listBase = a + 9;
    } else {
        for (uint32_t k = 0; k < v; ++k) counts[k] = Word(a + 2 + 6 * v + k);
        listBase = a + 2 + 6 * v + v;
    }
    uint64_t total = 0;
    for (uint32_t c : counts) total += c;
    if (listBase + total * 3 > m_words.size()) return false;
    size_t before = 0;
    for (uint32_t k = 0; k < v; ++k) {
        Variant var;
        const size_t w = a + 2 + 6 * k;
        var.atten = int32_t(Word(w));
        var.unused = int32_t(Word(w + 1));
        var.dist0 = int32_t(Word(w + 2));
        var.dist1 = int32_t(Word(w + 3));
        var.value = int32_t(Word(w + 4));
        var.flags = Word(w + 5);
        for (uint32_t s = 0; s < counts[k]; ++s) {
            const uint32_t id = Word(listBase + before + s);
            const uint32_t info = Word(listBase + total + before + s);
            const uint32_t fl = Word(listBase + 2 * total + before + s);
            Sample smp;
            smp.member = id & 0xffffff;
            smp.priority = uint8_t(id >> 24);
            smp.loops = uint8_t(info);
            smp.track = uint8_t(info >> 8);
            smp.soundIndex = uint16_t(info >> 16);
            smp.flags = uint8_t(fl);
            smp.length = float(fl >> 8) * 0.00024414062f;
            var.samples.push_back(smp);
        }
        before += counts[k];
        out->variants.push_back(std::move(var));
    }
    return true;
}

}  // namespace mma
