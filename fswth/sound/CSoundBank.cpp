#include "fswth/sound/CSoundBank.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CWaveBank.h"
#include "fswth/runtime/missing.h"
#include "fswth/runtime/strings.h"

namespace fswth {

// Of the PC tool's checksum only the first half: the rest is zero in the original too.
static const unsigned short s_aCRCTable[256] = {0, 4489, 8978, 12955, 17956, 22445, 25910, 29887, 35912,
        40385, 44890, 48851, 51820, 56293, 59774, 63735, 4225, 264, 13203, 8730, 22181, 18220, 30135, 25662, 40137,
        36160, 49115, 44626, 56045, 52068, 63999, 59510, 8450, 12427, 528, 5017, 26406, 30383, 17460, 21949, 44362,
        48323, 36440, 40913, 60270, 64231, 51324, 55797, 12675, 8202, 4753, 792, 30631, 26158, 21685, 17724, 48587,
        44098, 40665, 36688, 64495, 60006, 55549, 51572, 16900, 21389, 24854, 28831, 1056, 5545, 10034, 14011,
        52812, 57285, 60766, 64727, 34920, 39393, 43898, 47859, 21125, 17164, 29079, 24606, 5281, 1320, 14259, 9786,
        57037, 53060, 64991, 60502, 39145, 35168, 48123, 43634, 25350, 29327, 16404, 20893, 9506, 13483, 1584, 6073,
        61262, 65223, 52316, 56789, 43370, 47331, 35448, 39921, 29575, 25102, 20629, 16668, 13731, 9258, 5809, 1848,
        65487, 60998, 56541, 52564, 47595, 43106, 39673, 35696, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0};

static bool CCueCRCCompare(const CSoundBank::CCueCRC &a, const CSoundBank::CCueCRC &b) {
    return a._crcCue < b._crcCue;
}

template <typename T>
static T *At(CXACTSoundbankHeader *pHeader, unsigned int lOffset) {
    return pHeader ? reinterpret_cast<T *>(reinterpret_cast<unsigned char *>(pHeader) + lOffset) : nullptr;
}

CSoundBank::CSoundBank(CRC crcName, void *pData, unsigned int lDataSize, bool bDataOwner)
    : _crcName(crcName), _pData(static_cast<unsigned char *>(pData)), _lDataSize(lDataSize), _bDataOwner(bDataOwner),
      _pXACTHeader(static_cast<CXACTSoundbankHeader *>(pData)), _nCues(0), _pCues(nullptr) {
    _pXACTCues = At<CXACTSoundbankCue>(_pXACTHeader, sizeof(CXACTSoundbankHeader));
    _pXACTSounds = reinterpret_cast<CXACTSoundbankSound *>(_pXACTCues + _pXACTHeader->_nCues);
    _pXACTRPCs = At<CXACTSoundbankRPC>(_pXACTHeader, _pXACTHeader->_lOffsetRPC);
}

CSoundBank::~CSoundBank() {
    delete[] _pCues;
    if (_bDataOwner)
        delete[] _pData;
}

int CSoundBank::FindCueIndex(CRC crcName) const {
    const CCueCRC *pEnd = _pCues + _nCues;
    const CCueCRC *pCue = std::lower_bound<const CCueCRC *>(_pCues, pEnd, CCueCRC{crcName, 0}, CCueCRCCompare);
    return pCue != pEnd && pCue->_crcCue == crcName ? pCue->_lIndex : -1;
}

int CSoundBank::FindCueIndex(const char *pszName) const {
    return FindCueIndex(CRC(pszName));
}

// A cue is named "<bank>::<cue>"; a bank without its names has their checksums in place of the first one.
bool CSoundBank::GenerateCueTable() {
    if (!_pXACTHeader || !_pXACTHeader->_nCues || _pXACTHeader->_lFlags & 1)
        return false;
    const int nCues = _pXACTHeader->_nCues;
    std::vector<CRC> kCues(static_cast<size_t>(nCues));
    const char *pszFirst = reinterpret_cast<const char *>(_pData + _pXACTCues->_lOffsetName);
    if (!str::CompareNoCase(pszFirst, "CRC")) {
        std::memcpy(kCues.data(), pszFirst + 4, sizeof(CRC) * kCues.size());
    } else {
        for (int i = 0; i < nCues; i++) {
            CRC &crc = kCues[static_cast<size_t>(i)] = _crcName;
            crc.Append("::");
            crc.Append(reinterpret_cast<const char *>(_pData + _pXACTCues[i]._lOffsetName));
        }
    }
    SetCueTable(kCues.data(), nCues);
    return true;
}

bool CSoundBank::SetCueTable(CRC *pCues, int nCues) {
    delete[] _pCues;
    _pCues = nullptr;
    _nCues = 0;
    if (!pCues || !nCues)
        return false;
    _nCues = nCues;
    _pCues = new CCueCRC[static_cast<size_t>(nCues)];
    for (int i = 0; i < nCues; i++)
        _pCues[i] = {pCues[i], static_cast<unsigned short>(i)};
    std::stable_sort(_pCues, _pCues + nCues, CCueCRCCompare);
    return true;
}

CXACTSoundbankCue *CSoundBank::GetXACTCue(int lCueIndex) {
    return _pXACTHeader && lCueIndex < _pXACTHeader->_nCues ? _pXACTCues + lCueIndex : nullptr;
}

const char *CSoundBank::GetXACTCueName(int lCueIndex) {
    const CXACTSoundbankCue *pCue = GetXACTCue(lCueIndex);
    if (!pCue)
        return "Invalid Cue";
    const char *pszName = reinterpret_cast<const char *>(_pData + pCue->_lOffsetName);
    return !pCue->_lOffsetName || !std::memcmp(pszName, "CRC", 4) ? "No Name" : pszName;
}

CXACTSoundbankSound *CSoundBank::GetXACTSound(int lSoundIndex) {
    return _pXACTHeader && lSoundIndex < _pXACTHeader->_nSounds ? _pXACTSounds + lSoundIndex : nullptr;
}

CXACTSoundbankVariationHeader *CSoundBank::GetXACTVariation(unsigned int lVariationOffset) {
    return At<CXACTSoundbankVariationHeader>(_pXACTHeader, lVariationOffset);
}

CXACTSoundbankTrackEntry *CSoundBank::GetXACTTrack(unsigned int lTrackOffset) {
    return At<CXACTSoundbankTrackEntry>(_pXACTHeader, lTrackOffset);
}

CXACTSoundbankTrackEventHeader *CSoundBank::GetXACTTrackEvent(unsigned int lTrackOffset, int lEventIndex) {
    const CXACTSoundbankTrackEntry *pTrack = GetXACTTrack(lTrackOffset);
    if (!pTrack || lEventIndex < 0 || lEventIndex >= static_cast<int>(pTrack->_nEntries))
        return nullptr;
    auto *pEvent = At<CXACTSoundbankTrackEventHeader>(_pXACTHeader, pTrack->_lOffset);
    while (lEventIndex--)
        pEvent = reinterpret_cast<CXACTSoundbankTrackEventHeader *>(reinterpret_cast<unsigned char *>(pEvent + 1) +
                                                                   pEvent->_lSize);
    return pEvent;
}

CXACTSoundbankTransitionHeader *CSoundBank::GetXACTTransition(unsigned int lTransitionOffset) {
    return At<CXACTSoundbankTransitionHeader>(_pXACTHeader, lTransitionOffset);
}

CXACTSoundbankTransitionEntry *CSoundBank::GetXACTTransitionEntry(unsigned int lTransitionOffset,
        int lTransitionIndex) {
    CXACTSoundbankTransitionHeader *pTransition = GetXACTTransition(lTransitionOffset);
    if (!pTransition || lTransitionIndex < 0 || lTransitionIndex >= pTransition->_nEntries)
        return nullptr;
    return reinterpret_cast<CXACTSoundbankTransitionEntry *>(pTransition + 1) + lTransitionIndex;
}

CXACTSoundbankRPC *CSoundBank::GetXACTRPC(int lRPCIndex) {
    return _pXACTHeader && lRPCIndex < _pXACTHeader->_nRPCs ? _pXACTRPCs + lRPCIndex : nullptr;
}

CXACTSoundbankRPC *CSoundBank::GetXACTRPC(const char *pszParameter, int lSoundIndex) {
    for (int i = 0; _pXACTHeader && i < _pXACTHeader->_nRPCs; i++)
        if (_pXACTRPCs[i]._lSoundIndex == lSoundIndex && !str::CompareNoCase(pszParameter, _pXACTRPCs[i]._szFriendlyName, 16))
            return _pXACTRPCs + i;
    return nullptr;
}

CXACTSoundbankRPCMapping *CSoundBank::GetXACTRPCMapping(CXACTSoundbankRPC *pXACTRPC, int lMappingIndex) {
    if (!_pXACTHeader || !pXACTRPC || lMappingIndex >= pXACTRPC->_nMappingEntries)
        return nullptr;
    return At<CXACTSoundbankRPCMapping>(_pXACTHeader, pXACTRPC->_lMappingTableOffset) + lMappingIndex;
}

CXACTSoundbank3DParameters *CSoundBank::GetXACT3DParameters(int l3DParameterIndex) {
    return _pXACTHeader
            ? At<CXACTSoundbank3DParameters>(_pXACTHeader, _pXACTHeader->_lOffset3DParameters) + l3DParameterIndex
            : nullptr;
}

CWaveBank *CSoundBank::GetWaveBank(int lBankIndex) {
    if (!_pXACTHeader || lBankIndex < 0 || lBankIndex >= _pXACTHeader->_nWavebankNames)
        return nullptr;
    const CRC name(GetWaveBankName(lBankIndex));
    CWaveBank *pBank = CSoundEngine::Get().FindWaveBank(name);
    if (!pBank)
        missing::Note(missing::WAVE_BANK, name.crc);
    return pBank;
}

const char *CSoundBank::GetWaveBankName(int lBankIndex) {
    static char szName[17];
    if (!_pXACTHeader || lBankIndex < 0 || lBankIndex >= _pXACTHeader->_nWavebankNames)
        return "N/A";
    std::memcpy(szName, _pData + _pXACTHeader->_lOffsetWavebankNames + lBankIndex * 16, 16);
    return szName;
}

unsigned short CSoundBank::CalcCRC(const unsigned char *pData, uint32_t lSize) {
    unsigned short crc = 0xffff;
    while (lSize--)
        crc = static_cast<unsigned short>(crc >> 8 | s_aCRCTable[(*pData++ ^ crc) & 0xff]);
    return crc;
}

const char *CSoundBank::GetName() const {
    return _pXACTHeader ? _pXACTHeader->_szName : nullptr;
}

CRC CSoundBank::GetNameCRC() const {
    return _crcName;
}

}  // namespace fswth
