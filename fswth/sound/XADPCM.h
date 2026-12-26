#pragma once
#include "fswth/fwd.h"

namespace fswth {

int XADPCMGetBlockBytes(int nChannels);
int XADPCMGetBlockSamples(int nChannels);
bool XADPCMDecodeMonoBlock(short *pOutput, const unsigned char *pBlock);
bool XADPCMDecodeStereoBlock(short *pOutput, const unsigned char *pBlock);
bool XADPCMEncodeMonoBlock(unsigned char *pBlock, const short *pInput, int *pStepIndex);

}  // namespace fswth
