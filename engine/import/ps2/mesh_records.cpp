#include "import/ps2/mesh_records.h"

#include <cstring>
#include <initializer_list>
#include <vector>

namespace fsw::import::ps2 {

namespace {

constexpr uint32_t kSTRM = 0x4d525453;

uint32_t Rd32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
float AsFloat(uint32_t w) {
    float f;
    std::memcpy(&f, &w, 4);
    return f;
}

// The vertex data of one skinned vertex (bind space) the batch reader takes instead of the batch's position and
// normal slots
struct SkinVertex {
    float pos[3] = {0, 0, 0};
    float normal[3] = {0, 0, 0};
    uint8_t bones[3] = {0, 0, 0};
    int boneCount = 0;
    float weights[2] = {0, 0};
    uint16_t normalWord = 0;  // the 1:5:5:5 word the batch carries (bit 15: no triangle ends here)
};

// The record's batch slots as the mesh programs find them: a qword array written by the record's VIF codes (the
// load-time reading of the packet; nothing of it runs per frame). Same addressing as the original's data path:
// STCYCL / STMASK / STROW / STCOL / STMOD / BASE / OFFSET and the double-buffered batch base, so a batch's slots are
// exactly the ones the program reads.
class BatchSlots {
public:
    static constexpr int kQwords = 1024;
    uint32_t w[kQwords][4]{};
    uint8_t written[kQwords]{};  // bit i: word i written by this record
    uint32_t cl = 4, wl = 1, mode = 0, mask = 0, row[4]{}, col[4]{};
    uint32_t base = 0xb0, offset = 0xf3, tops = 0xb0, top = 0;  // MMI::VIEWPORT::MakeActive's BASE / OFFSET
    bool dbf = false;
    bool batchesOn = true;                    // false: MSCAL / MSCNT ignored (the colour stream's codes)
    bool (*onBatch)(BatchSlots&, void*) = nullptr;
    void* ctx = nullptr;
    std::string error;

    bool Run(const uint8_t* data, size_t qwords);

private:
    bool Unpack(uint32_t code, const uint8_t* bytes, size_t availWords, size_t* used);
    bool Start() {
        top = tops;
        tops = dbf ? base : base + offset;
        dbf = !dbf;
        return batchesOn && onBatch ? onBatch(*this, ctx) : true;
    }
};

bool BatchSlots::Unpack(uint32_t code, const uint8_t* bytes, size_t availWords, size_t* used) {
    const int cmd = int(code >> 24 & 0x7f);
    const int vl = cmd & 3, vn = cmd >> 2 & 3;
    const bool masked = (cmd & 0x10) != 0;
    const uint32_t imm = code & 0xffff;
    const bool usn = (imm & 0x4000) != 0, flg = (imm & 0x8000) != 0;
    uint32_t num = code >> 16 & 0xff;
    if (num == 0) num = 256;
    const uint32_t addr0 = (imm & 0x3ff) + (flg ? tops : 0);
    const uint32_t c = cl ? cl : 256, wcount = wl ? wl : 256;
    uint32_t dataVectors = num;
    if (wcount > c) dataVectors = (num / wcount) * c + (num % wcount < c ? num % wcount : c);
    const int bitsPer = vl == 3 ? 16 : (vn + 1) * (32 >> vl);
    const size_t nwords = (size_t(dataVectors) * size_t(bitsPer) + 31) / 32;
    if (nwords > availWords) {
        error = "UNPACK data past the end of the record";
        return false;
    }
    *used = nwords;
    size_t bitPos = 0;
    auto element = [&](int size) -> uint32_t {
        uint32_t v = 0;
        const size_t byte = bitPos / 8;
        if (size == 32) std::memcpy(&v, bytes + byte, 4);
        else if (size == 16) {
            uint16_t h;
            std::memcpy(&h, bytes + byte, 2);
            v = usn ? h : uint32_t(int32_t(int16_t(h)));
        } else {
            const uint8_t b = bytes[byte];
            v = usn ? b : uint32_t(int32_t(int8_t(b)));
        }
        bitPos += size_t(size);
        return v;
    };
    for (uint32_t n = 0; n < num; ++n) {
        uint32_t qaddr, cycle;
        bool fill = false;
        if (wcount <= c) {
            qaddr = addr0 + (n / wcount) * c + (n % wcount);
            cycle = n % wcount;
        } else {
            qaddr = addr0 + n;
            cycle = n % wcount;
            fill = cycle >= c;
        }
        const uint32_t qa = qaddr & (kQwords - 1);
        uint32_t d[4] = {0, 0, 0, 0};
        bool have[4] = {false, false, false, false};
        if (!fill) {
            if (vl == 3) {
                uint16_t h;
                std::memcpy(&h, bytes + bitPos / 8, 2);
                bitPos += 16;
                d[0] = (h & 0x1fu) << 3;
                d[1] = (h >> 5 & 0x1fu) << 3;
                d[2] = (h >> 10 & 0x1fu) << 3;
                d[3] = (h >> 15 & 1u) << 7;
                have[0] = have[1] = have[2] = have[3] = true;
            } else {
                const int size = 32 >> vl;
                for (int i = 0; i <= vn; ++i) d[i] = element(size), have[i] = true;
                if (vn == 0) d[1] = d[2] = d[3] = d[0], have[1] = have[2] = have[3] = true;
            }
        }
        const uint32_t mcycle = cycle < 3 ? cycle : 3;
        for (int i = 0; i < 4; ++i) {
            uint32_t m = masked ? (mask >> (mcycle * 8 + uint32_t(i) * 2) & 3u) : 0u;
            if (m == 0 && !have[i]) {
                if (!fill) continue;
                m = 1;
            }
            switch (m) {
            case 0:
                if (mode == 1) d[i] += row[i];
                else if (mode == 2) d[i] = row[i] += d[i];
                w[qa][i] = d[i];
                break;
            case 1: w[qa][i] = row[i]; break;
            case 2: w[qa][i] = col[mcycle]; break;
            default: continue;  // write protect
            }
            written[qa] |= uint8_t(1u << i);
        }
    }
    return true;
}

bool BatchSlots::Run(const uint8_t* data, size_t qwords) {
    const size_t total = qwords * 4;
    size_t i = 0;
    while (i < total) {
        const uint32_t code = Rd32(data + i++ * 4);
        const uint32_t cmd = code >> 24 & 0x7f, num = code >> 16 & 0xff, imm = code & 0xffff;
        switch (cmd) {
        case 0x00: break;                                                  // NOP
        case 0x01: cl = imm & 0xff, wl = imm >> 8 & 0xff; break;           // STCYCL
        case 0x02: offset = imm & 0x3ff, dbf = false, tops = base; break;  // OFFSET
        case 0x03: base = imm & 0x3ff; break;                              // BASE
        case 0x04: break;                                                  // ITOP (the programs do not read it)
        case 0x05: mode = imm & 3; break;                                  // STMOD
        case 0x06: case 0x07: case 0x10: case 0x11: case 0x13: break;      // MSKPATH3, MARK, FLUSH*
        case 0x14: case 0x15: case 0x17:                                   // MSCAL, MSCALF, MSCNT: a batch
            if (!Start()) return false;
            break;
        case 0x20:                                                         // STMASK
            if (i + 1 > total) return error = "STMASK past the end", false;
            mask = Rd32(data + i++ * 4);
            break;
        case 0x30: case 0x31:                                              // STROW, STCOL
            if (i + 4 > total) return error = "STROW / STCOL past the end", false;
            for (int k = 0; k < 4; ++k) (cmd == 0x30 ? row : col)[k] = Rd32(data + i++ * 4);
            break;
        case 0x4a: i += size_t(num ? num : 256) * 2; break;                // MPG: the programs are fixed
        case 0x50: case 0x51:                                              // DIRECT / DIRECTHL: not mesh data
            i = (i + 3) & ~size_t(3);
            i += size_t(imm ? imm : 65536) * 4;
            break;
        default:
            if (cmd < 0x60) return error = "unknown VIF command 0x" + std::to_string(cmd), false;
            {
                size_t used = 0;
                if (!Unpack(code, data + i * 4, total - i, &used)) return false;
                i += used;
            }
        }
    }
    if (i > total) return error = "record ends inside a command", false;
    return true;
}

// Builds the mesh from the batches as the programs read them (the slot layout: mesh_records.h)
struct Builder {
    scene::MeshGeometry* geo = nullptr;
    scene::MeshColours* col = nullptr;
    MeshRecordStats st;
    // skinned: the current batch's vertices (bind space)
    const std::vector<SkinVertex>* skin = nullptr;
    std::string error;
};

void AddTriangle(scene::MeshGeometry* g, uint32_t a, uint32_t b, uint32_t c, bool culled, bool* newBatch) {
    if (g->runs.empty() || g->runs.back().culled != culled || *newBatch) {
        *newBatch = false;
        scene::IndexRun r;
        r.first = uint32_t(g->indices.size());
        r.culled = culled;
        g->runs.push_back(r);
    }
    g->indices.push_back(a), g->indices.push_back(b), g->indices.push_back(c);
    g->runs.back().count += 3;
}

bool ReadBatch(BatchSlots& m, void* ctx) {
    Builder& B = *static_cast<Builder*>(ctx);
    const uint32_t top = m.top;
    auto stale = [&](uint32_t q, uint8_t words) {
        if ((m.written[q & 1023] & words) != words) ++B.st.staleReads;
    };
    auto staleUv = [&](uint32_t q) {
        if ((m.written[q & 1023] & 3) != 3) ++B.st.staleUvReads;
    };
    const uint32_t* hdr = m.w[top & 1023];
    stale(top, 0xf);
    const uint32_t flags = hdr[0];
    const int count = int(hdr[1] & 0xffff);
    const bool single = (hdr[2] & 0xffff) != 0;
    const float sign = float(int32_t(hdr[3]));
    if (top + 3 + uint32_t(count) * 4 > uint32_t(BatchSlots::kQwords)) {
        B.error = "batch past the end of the slots";
        return false;
    }
    const bool floatPositions = (flags & 2) != 0, fixedUv = (flags & 4) != 0;
    if (B.skin && (!floatPositions || size_t(count) > B.skin->size())) {
        B.error = "skinned batch does not match its vertices";
        return false;
    }
    const uint32_t* scale = m.w[(top + 1) & 1023];
    const uint32_t* offset = m.w[(top + 2) & 1023];
    if (!floatPositions && !B.skin) stale(top + 1, 7), stale(top + 2, 7);
    const uint32_t* col0 = m.w[(top + 5) & 1023];
    if (single && count > 0) stale(top + 5, 0xf);
    ++B.st.batches;
    B.st.vertices += count;
    if (sign == 0.0f) ++B.st.uncullBatches;

    scene::MeshGeometry& g = *B.geo;
    const uint32_t first = uint32_t(g.vertices.size());
    bool newBatch = true;  // the batch's triangles start a run of their own
    for (int k = 0; k < count; ++k) {
        const uint32_t b = top + 3 + uint32_t(k) * 4;
        render::MeshVertex v;
        const uint32_t* qp = m.w[b & 1023];
        const uint32_t* qn = m.w[(b + 1) & 1023];
        const uint32_t* qc = single ? col0 : m.w[(b + 2) & 1023];
        const uint32_t* qt = m.w[(b + 3) & 1023];
        if (B.skin) {
            const SkinVertex& s = (*B.skin)[size_t(k)];
            for (int i = 0; i < 3; ++i) v.pos[i] = s.pos[i], v.normal[i] = s.normal[i];
            v.weights[0] = s.weights[0], v.weights[1] = s.weights[1];
            for (int i = 0; i < s.boneCount; ++i) v.bones[i] = s.bones[i];
            v.flags |= uint32_t(s.boneCount) << 8;
        } else {
            stale(b, 7), stale(b + 1, 7);
            for (int i = 0; i < 3; ++i) {
                v.pos[i] = floatPositions ? AsFloat(qp[i])
                                          : float(int32_t(qp[i])) * AsFloat(scale[i]) + AsFloat(offset[i]);
                v.normal[i] = float(int32_t(qn[i])) * 0.00806452f - 1.0f;  // LOI 0.00806452 (1 / 124)
            }
        }
        stale(b + 1, 8);
        if (!single) stale(b + 2, 0xf);
        staleUv(b + 3);
        for (int i = 0; i < 2; ++i) v.uv[i] = fixedUv ? float(int32_t(qt[i])) / 4096.0f : AsFloat(qt[i]);
        for (int i = 2; i < 4; ++i) {
            v.uv[i] = fixedUv ? float(int32_t(qt[i])) / 4096.0f : AsFloat(qt[i]);
            v.uvLightmap[i - 2] = fixedUv ? float(int32_t(qt[i])) / 32768.0f : AsFloat(qt[i]);
        }
        if (single) v.flags |= render::kVertexUniformColour;
        uint32_t rgba = 0;
        for (int i = 0; i < 4; ++i) {
            const int32_t c = int32_t(qc[i]);
            if (c < 0 || c > 255) ++B.st.colourOutOfRange;
            rgba |= uint32_t(c & 0xff) << (8 * i);
        }
        g.vertices.push_back(v);
        B.col->rgba.push_back(rgba);
        // the strip: vertex k ends the triangle (k-2, k-1, k) unless its normal's w says otherwise (ADC: bit 15 of
        // w + 0x7fff); the original's back-face test keeps it when cz * s >= 0, cz the screen-space cross product
        // (twice Vulkan's signed area), s the header sign, negated on odd k: wound counter-clockwise when s > 0
        const uint32_t flag = qn[3] & 0xffff;
        const bool adc = ((flag + 0x7fffu) & 0x8000u) != 0;
        if (k >= 2 && !adc) {
            const float s = (k & 1) ? -sign : sign;
            const uint32_t i0 = first + uint32_t(k) - 2, i1 = first + uint32_t(k) - 1, i2 = first + uint32_t(k);
            if (s > 0.0f) AddTriangle(&g, i0, i1, i2, true, &newBatch);
            else AddTriangle(&g, i1, i0, i2, s != 0.0f, &newBatch);
            ++B.st.triangles;
        }
    }
    return true;
}

// gWhiteColorStream 0x501690: UNPACK V4-8 USN FLG of 62 colours to slot 5 (every byte 0x80), 16 qwords
const std::vector<uint8_t>& WhiteColorStream() {
    static const std::vector<uint8_t> s = [] {
        std::vector<uint8_t> v(16 * 16, 0x80);
        const uint32_t code = 0x6e3ec005u;
        std::memcpy(v.data(), &code, 4);
        std::memset(v.data() + 15 * 16 + 4 * 3, 0, 4);
        return v;
    }();
    return s;
}

bool Fail(std::string* error, const std::string& why) {
    if (error) *error = why;
    return false;
}

}  // namespace

bool DecodeStaticRecord(const uint8_t* record, size_t limit, bool chain, const uint8_t* colourStream,
                        size_t colourLimit, scene::MeshGeometry* geometry, scene::MeshColours* colours,
                        std::string* error, MeshRecordStats* stats) {
    BatchSlots m;
    Builder B;
    B.geo = geometry;
    B.col = colours;
    m.onBatch = ReadBatch;
    m.ctx = &B;
    auto done = [&](bool ok, const std::string& why) {
        if (stats) *stats = B.st;
        if (!ok) return Fail(error, why);
        return true;
    };
    if (limit < 32) return done(false, "record too short");
    if (!chain) {
        // FUN_004e0ea8: one REF of the packet (its own tag qword, then the codes); STCYCL 4, 1 rides on the tag
        const size_t qwc = Rd32(record + 16) & 0xffff;
        if (32 + qwc * 16 > limit) return done(false, "packet past the end");
        if (!m.Run(record + 32, qwc)) return done(false, B.error.empty() ? m.error : B.error);
        return done(true, {});
    }
    // FUN_003dabd0: per entry the colour stream's entry (or gWhiteColorStream), then the entry's REF
    const uint8_t* base = record + 16;
    const uint32_t entries = Rd32(base);
    const uint8_t* strm =
        colourStream && colourLimit >= 16 && Rd32(colourStream) == kSTRM ? colourStream : nullptr;
    const uint32_t strmCount = strm ? Rd32(strm + 4) : 0, strmBase = strm ? Rd32(strm + 8) : 0;
    for (uint32_t i = 0; i < entries; ++i) {
        if (24 + size_t(i) * 8 + 8 > limit) return done(false, "chain entry past the end");
        const uint32_t tag = Rd32(base + 8 + i * 8), addr = Rd32(base + 12 + i * 8);
        const size_t qwc = tag & 0xffff;
        if (16 + size_t(addr) + qwc * 16 > limit) return done(false, "chain data past the end");
        m.batchesOn = false;
        bool sent = false;
        if (strm && i < strmCount && 16 + size_t(i) * 8 + 8 <= colourLimit) {
            const uint32_t ctag = Rd32(strm + 16 + i * 8), caddr = Rd32(strm + 20 + i * 8);
            const size_t cq = ctag & 0xffff;
            if (size_t(strmBase) + caddr + cq * 16 <= colourLimit) {
                m.Run(strm + strmBase + caddr, cq);
                sent = true;
            }
        }
        if (!sent) m.Run(WhiteColorStream().data(), 16);
        m.batchesOn = true;
        if (!m.Run(base + addr, qwc)) return done(false, B.error.empty() ? m.error : B.error);
    }
    return done(true, {});
}

bool DecodeSkinnedRecord(const uint8_t* vertices, size_t vertexBytes, const uint8_t* commands, size_t commandBytes,
                         scene::MeshGeometry* geometry, scene::MeshColours* colours, std::string* error,
                         MeshRecordStats* stats, bool pieces) {
    BatchSlots m;
    Builder B;
    B.geo = geometry;
    B.col = colours;
    m.onBatch = ReadBatch;
    m.ctx = &B;
    geometry->skinned = true;
    auto fail = [&](const std::string& why) {
        if (stats) *stats = B.st;
        return Fail(error, "skin: " + why);
    };
    // PS2SkinMesh's walk (mesh_records.h; the command format is in RE.md "Skinned meshes"): per vertex its matrices
    // (A, B, C as loaded last) and weights instead of the skinned result
    SkinVertex slots[64];
    int mat[3] = {-1, -1, -1};  // matrix indices of A, B, C (-1: never loaded)
    size_t s = 0, src = 0;
    if (pieces) {
        const auto word = [&](size_t at) { return size_t(commands[at]) | size_t(commands[at + 1]) << 8; };
        const size_t count = commandBytes >= 2 ? word(0) : 0;
        s = 2 + count * 4;
        if (s > commandBytes) return fail("parts past the commands");
        for (size_t i = 0; i < count; ++i) {
            const size_t bone = word(2 + i * 4), qwords = word(4 + i * 4), first = geometry->vertices.size();
            if (!qwords || src + qwords * 16 > vertexBytes || bone > 255) return fail("a part past the record");
            if (!m.Run(vertices + src + 16, qwords - 1)) return fail(B.error.empty() ? m.error : B.error);
            for (size_t v = first; v < geometry->vertices.size(); ++v)
                geometry->vertices[v].bones[0] = uint8_t(bone), geometry->vertices[v].flags |= 1u << 8;
            src += qwords * 16;
            m.cl = 4, m.wl = 1;  // the packet ends with STCYCL 4, 4; the next one's tag sets 4, 1 again
        }
    }
    auto next = [&](int8_t* v) {
        if (s >= commandBytes) return false;
        *v = int8_t(commands[s++]);
        return true;
    };
    std::vector<SkinVertex> batch;
    bool open = false;
    uint32_t batchCount = 0, header = 0;
    int8_t a0;
    if (!next(&a0)) return fail("no commands");
    for (int guard = 0; guard < 1 << 22; ++guard) {
        while (a0 < 0) {  // a cached vertex: the slot's vertex again, its own triangle flag (bit 6)
            if (!open || batch.size() >= batchCount) return fail("cached vertex outside a packet");
            SkinVertex v = slots[a0 & 0x3f];
            v.normalWord = uint16_t((v.normalWord & 0x7fff) | (uint32_t(uint8_t(a0)) << 9 & 0x8000));
            batch.push_back(v);
            ++B.st.cachedVertices;
            if (!next(&a0)) return fail("commands end inside the vertex list");
        }
        int op = a0 & 0x3c;
    dispatch:
        if (op == 0) {
            int8_t c8;
            if (!next(&c8)) return fail("commands end at a control byte");
            const uint8_t c = uint8_t(c8);
            const int kind = c >> 6;
            if (kind == 0) {
                if (open) return fail("commands end inside a packet");
                if (stats) *stats = B.st;
                return true;
            }
            if (kind == 1) {  // packet start: vertex count, qwc, the 4-byte batch header
                if (open) return fail("packet started inside a packet");
                if (s + 5 > commandBytes) return fail("packet header past the commands");
                batchCount = c & 0x3f;
                std::memcpy(&header, commands + s + 1, 4);
                s += 5;
                batch.clear();
                open = true;
            } else {  // packet end: the batch's header / positions / normals, then the REF of its own codes
                if (!open) return fail("packet finished outside a packet");
                if (batch.size() != batchCount) return fail("packet size does not match its vertices");
                if (s + 2 > commandBytes) return fail("REF past the commands");
                const size_t idx = size_t(commands[s]) | size_t(commands[s + 1]) << 8;
                s += 2;
                const size_t qwc = c & 0x3f, at = src + idx * 16;
                if (at + qwc * 16 > vertexBytes) return fail("REF past the record");
                // the packet's three UNPACKs (header V4-8 -> 0, positions V3-32 -> 3, normals V4-5 -> 4; FLG)
                const uint32_t n = batchCount;
                std::vector<uint8_t> pk(16 + n * 12 + 4 + ((n * 2 + 15) & ~15u), 0);
                uint32_t word = 0x6e018000u;
                std::memcpy(pk.data(), &word, 4);
                std::memcpy(pk.data() + 4, &header, 4);
                word = 0x68008003u | n << 16;
                std::memcpy(pk.data() + 8, &word, 4);
                for (uint32_t k = 0; k < n; ++k) std::memcpy(pk.data() + 12 + k * 12, batch[k].pos, 12);
                const size_t na = 12 + n * 12;
                word = 0x6f008004u | n << 16;
                std::memcpy(pk.data() + na, &word, 4);
                for (uint32_t k = 0; k < n; ++k) std::memcpy(pk.data() + na + 4 + k * 2, &batch[k].normalWord, 2);
                pk.resize((pk.size() + 15) & ~size_t(15));
                if (!m.Run(pk.data(), pk.size() / 16)) return fail(m.error);
                B.skin = &batch;
                if (!m.Run(vertices + at, qwc)) return fail(B.error.empty() ? m.error : B.error);
                B.skin = nullptr;
                open = false;
            }
            if (!next(&a0)) return fail("commands end after a control byte");
            continue;
        }
        if (op >= 0x24) {  // matrix loads: A, B, AB, C, AC, BC, ABC
            const int which = ((op - 0x24) >> 2) + 1;
            for (int k = 0; k < 3; ++k) {
                if (!(which & (1 << k))) continue;
                if (s >= commandBytes) return fail("matrix index past the commands");
                mat[k] = commands[s++];
            }
            if (!next(&a0)) return fail("commands end after a matrix load");
            op = a0 & 0x3c;
            goto dispatch;
        }
        if (op == 0x20) return fail("invalid skinning op 0x20");
        if (src + 16 > vertexBytes) return fail("vertex past the record");
        if (!open || batch.size() >= batchCount) return fail("vertex outside a packet");
        SkinVertex v;
        std::memcpy(v.pos, vertices + src, 12);
        const uint32_t w = Rd32(vertices + src + 12);
        const float inv120 = 1.0f / 120.0f;  // 0x3c088889
        v.normal[0] = float((w & 31) << 3) * inv120 - 1.0f;
        v.normal[1] = float((w >> 5 & 31) << 3) * inv120 - 1.0f;
        v.normal[2] = float((w >> 10 & 31) << 3) * inv120 - 1.0f;
        v.normalWord = uint16_t(w & 0xffff);
        const float wt = float(int32_t((w >> 9) & 0x7f80)) / 32768.0f;  // ITOF15 of the weight byte << 7
        auto use = [&](std::initializer_list<int> which) {
            for (int k : which) {
                if (mat[k] < 0) return false;
                v.bones[v.boneCount++] = uint8_t(mat[k]);
            }
            return true;
        };
        bool ok = true;
        switch (op) {
        case 0x04: ok = use({0}); break;
        case 0x08: ok = use({1}); break;
        case 0x10: ok = use({2}); break;
        case 0x0c: ok = use({0, 1}), v.weights[0] = wt; break;
        case 0x14: ok = use({0, 2}), v.weights[0] = wt; break;
        case 0x18: ok = use({1, 2}), v.weights[0] = wt; break;
        case 0x1c: {
            if (s >= commandBytes) return fail("weight past the commands");
            const int32_t a = int32_t((w >> 9) & 0x7f80), b = int32_t(commands[s++]) << 7;
            ok = use({0, 1, 2});
            v.weights[0] = float(a) / 32768.0f;
            v.weights[1] = float(b) / 32768.0f;  // the third, (0x8000 - a - b) / 32768, is 1 - w0 - w1 exactly
            break;
        }
        default: return fail("unknown skinning op");
        }
        if (!ok) return fail("vertex uses a matrix that was never loaded");
        batch.push_back(v);
        src += 16;
        if (a0 & 0x40) slots[w >> 24 & 0x3f] = v;
        if (!next(&a0)) return fail("commands end after a vertex");
    }
    return fail("skinning commands do not end");
}

}  // namespace fsw::import::ps2
