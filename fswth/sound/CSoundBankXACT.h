#pragma once
#include "fswth/fwd.h"
#include "fswth/sound/CSoundBank.h"

namespace fswth {

class CSoundBankXACT : public CSoundBank {
public:
    CSoundBankXACT(const CSoundBankXACT &) = default;
    CSoundBankXACT(CRC, void *, unsigned int, bool);
    int FindCueIndex(const char *) const;
    int FindCueIndex(CRC) const;
    virtual bool Prepare(int lCueIndex, CSoundCue **ppCue) override;
    IXACTSoundBank *GetXACTSoundBank() const;
    virtual ~CSoundBankXACT();
    CSoundBankXACT &operator=(const CSoundBankXACT &) = default;

    IXACTSoundBank *_pXACTSoundBank;
};

}  // namespace fswth
