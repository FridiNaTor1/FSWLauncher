#pragma once
#include "fswth/fwd.h"
#include "fswth/sound/CSoundSource.h"

namespace fswth {

class CSoundSourceXACT : public CSoundSource {
public:
    virtual bool IsIdle() override;
    CSoundSourceXACT(const CSoundSourceXACT &) = default;
    CSoundSourceXACT(SOUNDSOURCETYPE eType);
    virtual ~CSoundSourceXACT();
    virtual void Reset(SOUNDSOURCEPRIORITY ePriority) override;
    virtual bool Update(float fDelta) override;
    CSoundSourceXACT &operator=(const CSoundSourceXACT &) = default;
};

}  // namespace fswth
