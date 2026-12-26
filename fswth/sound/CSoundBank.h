#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/sound/CSoundUnknown.h"

namespace fswth {

struct CXACTSoundbankCue {
    unsigned short _lFlags;
    unsigned short _lSoundIndex;
    unsigned int _lOffsetName;
    unsigned int _lOffsetVariations;
    unsigned short _lCrossfadeEventIndex;
    unsigned short _lHashValue;
    unsigned int _lOffsetTransition : 27;
    unsigned int _lTransitionVariableIndex : 5;
};

struct CXACTSoundbankSound {
    union {
        unsigned int _lTrackOffset;
        union {
            union {
                struct {
                    unsigned short _lWaveIndex;
                    unsigned short _lBankIndex;
                } _kWaveSource;
                struct {
                    unsigned short _lWaveIndex;
                    unsigned short _lBankIndex;
                } _kEffectSource;
                struct {
                    unsigned short _lWaveIndex;
                    unsigned short _lBankIndex;
                } _kVariation;
            };
        } _kPlayDesc;
    };
    struct {
        unsigned short _lVolume : 9;
        unsigned short _lLFEVolume : 7;
    } _kVolume;
    unsigned short _lPitch;
    unsigned char _lTrackCount;
    unsigned char _lLayer;
    unsigned char _lCategory;
    unsigned char _lFlags;
    unsigned short _l3DParametersIndex;
    unsigned char _lPriority;
    unsigned char _lI3DL2Volume;
    struct {
        unsigned short _lVolume : 9;
        unsigned short _lLFEVolume : 7;
    } _kParametricEQ;
};

struct CXACTSoundbankVariationHeader {
    unsigned int _nEntries : 13;
    unsigned int _lType : 4;
    unsigned int _lLastEntry : 13;
    unsigned int _bUseLastEntry : 1;
    unsigned int _lReserved : 1;
};

struct CXACTSoundbankTrackEntry {
    uint32_t _nEntries : 8;
    uint32_t _lOffset : 24;
};

struct CXACTSoundbankTrackEventHeader {
    uint32_t _eType : 8;
    uint32_t _lTimeStamp : 24;
    unsigned char _lSize;
    unsigned char _lFlags;
    union {
        unsigned short _nLoops;
        unsigned short _nSteps;
        unsigned short _lExtraFlags;
    };
};

struct CXACTSoundbankRPC {
    unsigned short _lSoundIndex;
    unsigned char _lFlags;
    unsigned char _nMappingEntries;
    unsigned int _lMappingTableOffset;
    char _szFriendlyName[16];
};

struct CXACTSoundbankRPCCurveCoordinate {
    unsigned short _lX;
    short _lY;
};

struct CXACTSoundbankRPCMapping {
    unsigned short _lTrackIndex;
    unsigned short _lParameterID;
    CXACTSoundbankRPCCurveCoordinate _akCoordinates[4];
    unsigned char _abDeviations[3];
    unsigned char _lReserved;
};

struct CXACTSoundbank3DParameters {
    unsigned short _lInsideCone;
    unsigned short _lOutsideCone;
    float _fConeOutsideVolume;
    float _fMinimumDistance;
    float _fMaximumDistance;
    float _fDistanceFactor;
    float _fRolloffFactor;
    float _fDopplerFactor;
    unsigned char _eMode;
    unsigned char _nRolloffPointCount;
    unsigned char _alRollfoffPoints[10];
};

struct CXACTSoundbankTransitionHeader {
    unsigned short _nEntries;
    unsigned short _lLastEntry;
};

struct CXACTSoundbankTransitionEntry {
    unsigned short _lFlags;
    unsigned short _lSoundIndex;
    unsigned short _lCrossFadeIn;
    unsigned short _lCrossFadeOut;
    uint32_t _lFromMarkerLow;
    uint32_t _lFromMarkerHigh;
    uint32_t _lToMarkerLow;
    uint32_t _lToMarkerHigh;
};

struct CXACTSoundbankHeader {
    union {
        char _szID[4];
        uint32_t _lSignature;
    };
    unsigned short _lVersion;
    unsigned short _lCRC;
    unsigned int _lOffsetWavebankNames;
    unsigned int _lOffsetCrossfadeEvents;
    unsigned int _lOffset3DParameters;
    unsigned int _lOffsetRPC;
    unsigned short _lFlags;
    unsigned short _nHashEntries;
    unsigned short _nSounds;
    unsigned short _nCues;
    unsigned short _nRPCs;
    unsigned short _nWavebankNames;
    unsigned int _lOffsetTransitions;
    char _szName[16];
};

class CSoundBank : public CSoundUnknown {
public:
    struct CCueCRC {
        CRC _crcCue;
        unsigned short _lIndex;
    };

    CSoundBank(const CSoundBank &) = default;
    CSoundBank(CRC, void *, unsigned int, bool);
    int FindCueIndex(const char *pszName) const;
    int FindCueIndex(CRC) const;
    CXACTSoundbankCue *GetXACTCue(int lCueIndex);
    const char *GetXACTCueName(int lCueIndex);
    CXACTSoundbankSound *GetXACTSound(int lSoundIndex);
    CXACTSoundbankVariationHeader *GetXACTVariation(unsigned int lVariationOffset);
    CXACTSoundbankTrackEntry *GetXACTTrack(unsigned int lTrackOffset);
    CXACTSoundbankTrackEventHeader *GetXACTTrackEvent(unsigned int lTrackOffset, int lEventIndex);
    CXACTSoundbankRPC *GetXACTRPC(const char *pszParameter, int lSoundIndex);
    CXACTSoundbankRPC *GetXACTRPC(int lRPCIndex);
    CXACTSoundbankRPCMapping *GetXACTRPCMapping(CXACTSoundbankRPC *pXACTRPC, int lMappingIndex);
    CXACTSoundbank3DParameters *GetXACT3DParameters(int l3DParameterIndex);
    CXACTSoundbankTransitionHeader *GetXACTTransition(unsigned int lTransitionOffset);
    CXACTSoundbankTransitionEntry *GetXACTTransitionEntry(unsigned int lTransitionOffset, int lTransitionIndex);
    CWaveBank *GetWaveBank(int lBankIndex);
    const char *GetWaveBankName(int lBankIndex);
    bool SetCueTable(CRC *pCues, int nCues);
    bool GenerateCueTable();
    const char *GetName() const;
    CRC GetNameCRC() const;
    virtual bool Prepare(int, CSoundCue **) = 0;
    virtual ~CSoundBank();
    static unsigned short CalcCRC(const unsigned char *pData, uint32_t lSize);
    CSoundBank &operator=(const CSoundBank &) = default;

    CRC _crcName;
    unsigned char *_pData;
    unsigned int _lDataSize;
    bool _bDataOwner;
    CXACTSoundbankHeader *_pXACTHeader;
    CXACTSoundbankCue *_pXACTCues;
    CXACTSoundbankSound *_pXACTSounds;
    CXACTSoundbankRPC *_pXACTRPCs;
    int _nCues;
    CSoundBank::CCueCRC *_pCues;
};

}  // namespace fswth
