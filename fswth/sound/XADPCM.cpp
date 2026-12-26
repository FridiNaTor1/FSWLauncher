#include "fswth/sound/XADPCM.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#if defined(__ARM_FEATURE_SAT)
#include <arm_acle.h>
#endif

namespace fswth {

static constexpr short s_asNextStep[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};
static constexpr short s_asStep[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34,
        37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337,
        371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272,
        2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487,
        12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

static int NextStepIndex(int nEncodedSample, int lStepIndex) {
    return std::clamp(lStepIndex + s_asNextStep[nEncodedSample], 0, 88);
}

static int EncodeSample(int nInputSample, int *pnPredictedSample, int nStepSize) {
    int nDifference = nInputSample - *pnPredictedSample;
    int nEncoded = 0;
    if (nDifference < 0) {
        nEncoded = 8;
        nDifference = -nDifference;
    }
    for (int nBit = 4; nBit; nBit >>= 1, nStepSize >>= 1) {
        if (nDifference >= nStepSize) {
            nEncoded |= nBit;
            nDifference -= nStepSize;
        }
    }
    // What is left of the difference is the error of the decoded sample; nStepSize is now an eighth of the step.
    nDifference = (nEncoded & 8) ? nDifference - nStepSize : nStepSize - nDifference;
    *pnPredictedSample = std::clamp(nInputSample + nDifference, -32768, 32767);
    return nEncoded;
}

// For each step index and encoded sample: what it adds to the prediction << 11 | the next step index * 16
static constexpr std::array<int32_t, 89 * 16> s_alDecode = [] {
    std::array<int32_t, 89 * 16> al{};
    for (int lStepIndex = 0; lStepIndex < 89; lStepIndex++) {
        for (int nEncoded = 0; nEncoded < 16; nEncoded++) {
            const int nStepSize = s_asStep[lStepIndex];
            const int nDifference = (((nEncoded & 7) * nStepSize) >> 2) + (nStepSize >> 3);
            al[size_t(lStepIndex * 16 + nEncoded)] = (nEncoded & 8 ? -nDifference : nDifference) * 2048 +
                                                     std::clamp(lStepIndex + s_asNextStep[nEncoded], 0, 88) * 16;
        }
    }
    return al;
}();

int XADPCMGetBlockBytes(int nChannels) {
    if (nChannels < 1 || nChannels > 6)
        return 0;
    const int nHeader = nChannels * 4;
    return nHeader + (((nHeader * 63 + 7) >> 3) + 7) / 8 * 8;
}

int XADPCMGetBlockSamples(int nChannels) {
    return nChannels << 6;
}

static int ToShort(int n) {
#if defined(__ARM_FEATURE_SAT)
    return __ssat(n, 16);
#else
    return std::clamp(n, -32768, 32767);
#endif
}

// A block: a header {short first sample, byte step index, byte} per channel, then groups of eight 4 bit samples per
// channel. The last 4 bits are not used.
template <int CHANNELS>
static void DecodeBlock(short *pOutput, const unsigned char *pBlock) {
    // A block that can't be one is silent: GOG's speechCommon-hd.xwb has 54 damaged lines, which would be loud noise.
    // (The original reads beyond the table of steps. The last byte of a header is 0 in every block of the game.)
    for (int c = 0; c < CHANNELS; c++) {
        if (pBlock[c * 4 + 2] > 88 || pBlock[c * 4 + 3]) {
            std::fill_n(pOutput, CHANNELS * 64, short(0));
            return;
        }
    }
    for (int c = 0; c < CHANNELS; c++) {
        const unsigned char *pGroup = pBlock + c * 4;
        short *pTo = pOutput + c;
        int16_t sFirst;
        std::memcpy(&sFirst, pGroup, 2);
        int nPredicted = *pTo = sFirst;
        uint32_t dwStep = pGroup[2] * 16u;
        for (int n = 0; n < 63;) {
            pGroup += CHANNELS * 4;
            uint32_t dwEncoded;
            std::memcpy(&dwEncoded, pGroup, 4);
            for (const int nEnd = std::min(n + 8, 63); n < nEnd; n++, dwEncoded >>= 4) {
                const int32_t l = s_alDecode[dwStep + (dwEncoded & 15)];
                nPredicted = ToShort(nPredicted + (l >> 11));
                dwStep = l & 0x7ff;
                pTo += CHANNELS;
                *pTo = short(nPredicted);
            }
        }
    }
}

bool XADPCMDecodeMonoBlock(short *pOutput, const unsigned char *pBlock) {
    DecodeBlock<1>(pOutput, pBlock);
    return true;
}

bool XADPCMDecodeStereoBlock(short *pOutput, const unsigned char *pBlock) {
    DecodeBlock<2>(pOutput, pBlock);
    return true;
}

bool XADPCMEncodeMonoBlock(unsigned char *pBlock, const short *pInput, int *pStepIndex) {
    int nPredicted = *pInput++;
    pBlock[0] = (unsigned char)nPredicted;
    pBlock[1] = (unsigned char)(nPredicted >> 8);
    pBlock[2] = (unsigned char)*pStepIndex;
    pBlock[3] = (unsigned char)(*pStepIndex >> 8);
    for (int n = 0; n < 64; n++) {
        int nEncoded = 0;
        if (n < 63) {
            nEncoded = EncodeSample(*pInput++, &nPredicted, s_asStep[*pStepIndex]);
            *pStepIndex = NextStepIndex(nEncoded, *pStepIndex);
        }
        if (n % 2)
            pBlock[4 + n / 2] |= (unsigned char)(nEncoded << 4);
        else
            pBlock[4 + n / 2] = (unsigned char)nEncoded;
    }
    return true;
}

}  // namespace fswth
