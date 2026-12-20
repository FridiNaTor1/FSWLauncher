#include "reference/vif.h"

#include <cstring>

namespace MMI {

float VuQword::f(int i) const {
    float v;
    std::memcpy(&v, &w[i], 4);
    return v;
}

int Vif1::UnpackBits(int vn, int vl) {
    if (vl == 3) return 16;  // V4-5 (RGBA 5551)
    return (vn + 1) * (32 >> vl);
}

void Vif1::Start(int addr) {
    top = tops;
    itop = itops;
    // double buffer: TOPS alternates between BASE and BASE + OFFSET
    tops = dbf ? base : base + offset;
    dbf = !dbf;
    if (onStart) onStart(*this, addr);
}

bool Vif1::Unpack(uint32_t code, const uint32_t* words, size_t avail, size_t* used) {
    const int cmd = int(code >> 24 & 0x7f);
    const int vl = cmd & 3, vn = cmd >> 2 & 3;
    const bool masked = (cmd & 0x10) != 0;
    const uint32_t imm = code & 0xffff;
    const bool usn = (imm & 0x4000) != 0, flg = (imm & 0x8000) != 0;
    uint32_t num = code >> 16 & 0xff;
    if (num == 0) num = 256;
    const uint32_t addr0 = (imm & 0x3ff) + (flg ? tops : 0);
    const uint32_t c = cl ? cl : 256, w = wl ? wl : 256;
    // vectors that carry data (filling writes take none)
    uint32_t dataVectors = num;
    if (w > c) {
        dataVectors = (num / w) * c + (num % w < c ? num % w : c);
    }
    const size_t bits = size_t(dataVectors) * size_t(UnpackBits(vn, vl));
    const size_t nwords = (bits + 31) / 32;
    if (nwords > avail) {
        m_error = "UNPACK data past the end of the packet";
        return false;
    }
    *used = nwords;
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(words);
    size_t bitPos = 0;
    auto element = [&](int size) -> uint32_t {  // next element of `size` bits, extended to 32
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
        if (w <= c) {
            qaddr = addr0 + (n / w) * c + (n % w);
            cycle = n % w;
        } else {
            qaddr = addr0 + n;
            cycle = n % w;
            fill = cycle >= c;
        }
        VuQword& q = mem[qaddr & (kMemQwords - 1)];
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
                for (int i = 0; i <= vn; ++i) {
                    d[i] = element(size);
                    have[i] = true;
                }
                if (vn == 0) {  // S-xx: the one value goes to every field
                    d[1] = d[2] = d[3] = d[0];
                    have[1] = have[2] = have[3] = true;
                }
            }
        }
        const uint32_t mcycle = cycle < 3 ? cycle : 3;
        for (int i = 0; i < 4; ++i) {
            uint32_t m = masked ? (mask >> (mcycle * 8 + uint32_t(i) * 2) & 3u) : 0u;
            if (m == 0 && !have[i]) {
                if (!fill) continue;  // field the format does not carry: left as it was
                m = 1;                // filling write without data: the row register
            }
            switch (m) {
            case 0:
                if (mode == 1) d[i] += row[i];
                else if (mode == 2) d[i] = row[i] += d[i];
                q.w[i] = d[i];
                break;
            case 1: q.w[i] = row[i]; break;
            case 2: q.w[i] = col[mcycle]; break;
            default: break;  // write protect
            }
        }
    }
    return true;
}

bool Vif1::Run(const uint8_t* data, size_t qwords, bool withTag) {
    const size_t total = qwords * 4;
    auto word = [&](size_t i) {
        uint32_t v;
        std::memcpy(&v, data + i * 4, 4);
        return v;
    };
    size_t i = withTag ? 2 : 0;
    while (i < total) {
        const uint32_t code = word(i++);
        const uint32_t cmd = code >> 24 & 0x7f, num = code >> 16 & 0xff, imm = code & 0xffff;
        switch (cmd) {
        case 0x00: break;                                          // NOP
        case 0x01: cl = imm & 0xff; wl = imm >> 8 & 0xff; break;   // STCYCL
        case 0x02: offset = imm & 0x3ff; dbf = false; tops = base; break;  // OFFSET
        case 0x03: base = imm & 0x3ff; break;                       // BASE
        case 0x04: itops = imm & 0x3ff; break;                      // ITOP
        case 0x05: mode = imm & 3; break;                           // STMOD
        case 0x06: case 0x07: case 0x10: case 0x11: case 0x13: break;  // MSKPATH3, MARK, FLUSHE, FLUSH, FLUSHA
        case 0x14: case 0x15: Start(int(imm) * 8); break;           // MSCAL, MSCALF
        case 0x17: Start(-1); break;                                // MSCNT
        case 0x20:                                                  // STMASK
            if (i + 1 > total) return m_error = "STMASK past the end", false;
            mask = word(i++);
            break;
        case 0x30: case 0x31:                                       // STROW, STCOL
            if (i + 4 > total) return m_error = "STROW / STCOL past the end", false;
            for (int k = 0; k < 4; ++k) (cmd == 0x30 ? row : col)[k] = word(i++);
            break;
        case 0x4a: {                                                // MPG: the programs are fixed (vu1mesh)
            const size_t n = num ? num : 256;
            i += n * 2;
            break;
        }
        case 0x50: case 0x51: {                                     // DIRECT / DIRECTHL: GIF data, not meshes
            i = (i + 3) & ~size_t(3);
            i += size_t(imm ? imm : 65536) * 4;
            break;
        }
        default:
            if (cmd >= 0x60) {
                size_t used = 0;
                if (!Unpack(code, reinterpret_cast<const uint32_t*>(data + i * 4), total - i, &used)) {
                    return false;
                }
                i += used;
            } else {
                m_error = "unknown VIF command 0x" + std::to_string(cmd);
                return false;
            }
        }
    }
    if (i > total) {
        m_error = "packet ends inside a command";
        return false;
    }
    return true;
}

}  // namespace MMI
