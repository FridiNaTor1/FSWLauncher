#pragma once
// The PS2 IPU (image processing unit) as Bolt3d's IPU movie streams use it: the IDEC command (intra macroblock
// decoding of an MPEG-2 style bitstream) followed by the colour-space conversion to RGB32 or RGB16, written from the
// IPU's documented behaviour (EE User's Manual, IPU chapter) and ISO/IEC 13818-2 (the bitstream syntax, VLC tables,
// inverse quantisation and IDCT the IPU implements).
//
// How the game drives it (SLES_531.14): MMI::BOLTIPUStreamKick 0x3d2420 / MMI::BOLTIPUInt 0x3d2680 per frame:
//   sceIpuInit (0x442560: reset, SETIQ with the MPEG default intra matrix, SETIQ flat 16 non-intra, SETVQ, SETTH 0),
//   CTRL = RST, BCLR, SETTH(0, 0), DMA the frame to the IPU, FDEC 0 (peek the frame's first 32 bits),
//   CTRL bits 16..23 = (first byte & 0xfb): IDP (bits 0-1), AS (bit 4), IVF (bit 5), QST (bit 6), MP1 (bit 7),
//   IDEC: FB = 8 (skip the first byte), QSC = 1, DTD = first byte bit 2, then either OFM = 0 (RGB32) or OFM = 1 + DTE = 1
//   (RGB16 dithered), reading (w / 16) * (h / 16) macroblocks out with the from-IPU DMA.
// DecodeIPUFrame below is that sequence; IpuIdec is the IDEC command itself.
#include <cstddef>
#include <cstdint>

namespace MMI {

// MSB-first bit reader over a byte buffer (the IPU's input FIFO). Reads past the end deliver zero bits (which the
// IDEC loop sees as a start code and stops at).
class IpuBits {
public:
    IpuBits(const uint8_t* data, size_t size) : m_data(data), m_size(size) {}
    uint32_t Peek(int n) const;     // next n bits (n <= 32) without consuming
    uint32_t Get(int n) { uint32_t v = Peek(n); Skip(n); return v; }
    void Skip(int n) { m_bit += size_t(n); }
    size_t BitPos() const { return m_bit; }
    size_t BitSize() const { return m_size * 8; }
    bool Overrun() const { return m_bit > m_size * 8; }

private:
    const uint8_t* m_data;
    size_t m_size;
    size_t m_bit = 0;
};

// IPU_CTRL decoding parameters (set from the frame's first byte by the game).
struct IpuCtrl {
    int idp = 0;      // intra DC precision: 0..3 = 8..11 bits
    bool as = false;  // alternate scan
    bool ivf = false; // intra VLC format (table B-15 instead of B-14)
    bool qst = false; // non-linear quantiser scale
    bool mp1 = false; // MPEG-1 bit stream (escape format, no mismatch control: oddification)
    static IpuCtrl FromHeaderByte(uint8_t b) {
        IpuCtrl c;
        c.idp = b & 3;
        c.as = (b >> 4) & 1;
        c.ivf = (b >> 5) & 1;
        c.qst = (b >> 6) & 1;
        c.mp1 = (b >> 7) & 1;
        return c;
    }
};

// IDEC command fields.
struct IpuIdecCmd {
    int qsc = 1;       // initial quantiser_scale_code (bits 16-20)
    bool dtd = false;  // dct_type present in each macroblock (bit 24)
    bool sgn = false;  // signed output (bit 25; not used by the game)
    bool dte = false;  // dither the RGB16 output (bit 26)
    bool ofm = false;  // output format: false = RGB32, true = RGB16 (bit 27)
};

// The IPU's internal state that survives between commands.
class IpuCore {
public:
    IpuCore();
    // sceIpuInit's state: the MPEG default intra matrix, flat 16 non-intra matrix, thresholds 0.
    void Init();
    // SETIQ: 64 values in the order the command receives them (the zig-zag scan order of the bitstream's matrices).
    void SetIntraMatrix(const uint8_t m[64]);
    // SETTH: alpha thresholds of the colour conversion (9 bits each).
    void SetThresholds(uint16_t th0, uint16_t th1) { m_th0 = th0; m_th1 = th1; }

    // IDEC: decodes macroblocks until a start code (23 zero bits where a macroblock address increment is expected)
    // or `maxMBs` are written; each macroblock goes to `out` in decode order: 256 RGB32 pixels (1024 bytes, R G B A
    // per pixel, 16x16 raster within the macroblock) or 256 RGB16 pixels (512 bytes, little-endian A1B5G5R5 as the
    // GS's PSMCT16). Returns the number of macroblocks written, -1 on a bitstream error (an invalid code).
    // With rasterWidth set, place each block directly into the final picture instead.
    int Idec(IpuBits& bits, const IpuCtrl& ctrl, const IpuIdecCmd& cmd, uint8_t* out, int maxMBs,
             int rasterWidth = 0, bool columnMajor = false);

    // The colour conversion of one decoded macroblock (Y 16x16, Cb/Cr 8x8, 0..255) to RGB32 / RGB16 (the CSC unit;
    // also what IDEC uses for its output).
    void CscRgb32(const uint8_t y[256], const uint8_t cb[64], const uint8_t cr[64], uint8_t* out, int pitch = 16) const;
    void CscRgb16(const uint8_t y[256], const uint8_t cb[64], const uint8_t cr[64], bool dither, uint8_t* out, int pitch = 16) const;

    // When set, Idec also stores each macroblock's decoded samples here (decode order, 384 bytes per macroblock:
    // Y 16x16, Cb 8x8, Cr 8x8) for comparisons and tools.
    uint8_t* yuvSink = nullptr;

private:
    bool DecodeBlock(IpuBits& bits, const IpuCtrl& ctrl, int comp, int qscale, int16_t blk[64]);
    uint8_t m_iqRaster[64];   // intra matrix by raster position
    uint16_t m_th0 = 0, m_th1 = 0;
    int m_dcPred[3] = {};
};

// One frame of a Bolt3d IPU stream (the bytes of a frame table entry): returns false on a decode error or when the
// frame has fewer macroblocks than the picture. `out` = width * height pixels, raster order: RGBA8 (rgb32) or
// little-endian A1B5G5R5 16-bit (rgb16, dithered as the game's IDEC command asks). `mbOrder` (optional, mbs * 1024 or
// mbs * 512 bytes) receives the IPU's output as the DMA writes it (macroblocks in decode order) for comparisons with
// the original's texture buffer.
// `columnMajor`: the macroblocks run down the columns (BIPU header flags bit 0, set in every MMIVIDEF stream).
bool DecodeIPUFrame(IpuCore& ipu, const uint8_t* data, size_t size, int width, int height, bool rgb32, uint8_t* out,
                    uint8_t* mbOrder = nullptr, bool columnMajor = false);

// The CSC unit's conversion of one sample (see ipu.cpp): Y, Cb, Cr (0..255) to R, G, B (0..255). The PS2 plays
// MPEG movies (sceMpeg) through the same IPU conversion, so the PSS player uses it too.
void IpuCsc(int y, int cb, int cr, uint8_t* r, uint8_t* g, uint8_t* b);
// The 8x8 inverse DCT: the double precision reference and the decoder's single precision one (same output).
void IpuIdctReference(const int16_t in[64], int16_t out[64]);
void IpuIdct(const int16_t in[64], int16_t out[64]);

// Rearranges macroblock-order IPU output (16x16 blocks) into a raster image. The order is the texture upload's
// (PS2STATE texture upload, SLES_531.14 PS2STATE.c of the export): TEXTURE formats 8 / 10 (IPU stream header flags
// bit 0 clear) send one 16x16 image transfer per macroblock, row by row; formats 9 / 11 (bit 0 set) one 16-pixel-wide,
// full-height transfer per column, so the macroblocks run top to bottom, then left to right.
void IpuMacroblocksToRaster(const uint8_t* mbs, int width, int height, int bytesPerPixel, uint8_t* out,
                            bool columnMajor = false);

// The tables (ISO/IEC 13818-2), exposed for tests.
extern const uint8_t kIpuZigzag[64];      // scan position -> raster position
extern const uint8_t kIpuAlternate[64];
extern const uint8_t kIpuDefaultIntraMatrix[64];  // as sceIpuInit sends it to SETIQ (scan order)
// The 4x4 dither matrix the IPU adds before truncating to 5 bits (IDEC DTE), by [row & 3][column & 3].
extern const int kIpuDither[4][4];
// Number of VLC table entries that collide with another (0 = every table is prefix-free).
int IpuTablesSelfCheck();

}  // namespace MMI
