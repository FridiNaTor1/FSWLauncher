#pragma once
#include "fswth/fwd.h"
#include "fswth/script/feats/CFeat.h"

namespace fswth {

class CLvlWonNoLossesAuthenticFeat : public CFeat {
public:
    CLvlWonNoLossesAuthenticFeat(const CLvlWonNoLossesAuthenticFeat &) = default;
    CLvlWonNoLossesAuthenticFeat();
    virtual ~CLvlWonNoLossesAuthenticFeat();
    virtual void SearchForFeat(CScoreTarget *pTarget) override;
    CLvlWonNoLossesAuthenticFeat &operator=(const CLvlWonNoLossesAuthenticFeat &) = default;
};

class CLvlWonHalfCoresNeverFiredFeat : public CFeat {
public:
    CLvlWonHalfCoresNeverFiredFeat(const CLvlWonHalfCoresNeverFiredFeat &) = default;
    CLvlWonHalfCoresNeverFiredFeat();
    virtual ~CLvlWonHalfCoresNeverFiredFeat();
    virtual void SearchForFeat(CScoreTarget *pTarget) override;
    CLvlWonHalfCoresNeverFiredFeat &operator=(const CLvlWonHalfCoresNeverFiredFeat &) = default;
};

class CPwnage : public CFeat {
public:
    CPwnage(const CPwnage &) = default;
    CPwnage();
    virtual ~CPwnage();
    virtual void SearchForFeat(CScoreTarget *pTarget) override;
    CPwnage &operator=(const CPwnage &) = default;
};

class CLvlWonNoLoadsSgtMajor : public CFeat {
public:
    CLvlWonNoLoadsSgtMajor(const CLvlWonNoLoadsSgtMajor &) = default;
    CLvlWonNoLoadsSgtMajor();
    virtual ~CLvlWonNoLoadsSgtMajor();
    virtual void SearchForFeat(CScoreTarget *pTarget) override;
    CLvlWonNoLoadsSgtMajor &operator=(const CLvlWonNoLoadsSgtMajor &) = default;
};

class CLvlWonOneCharacterLeftFeat : public CFeat {
public:
    CLvlWonOneCharacterLeftFeat(const CLvlWonOneCharacterLeftFeat &) = default;
    CLvlWonOneCharacterLeftFeat();
    virtual ~CLvlWonOneCharacterLeftFeat();
    virtual void SearchForFeat(CScoreTarget *pTarget) override;
    CLvlWonOneCharacterLeftFeat &operator=(const CLvlWonOneCharacterLeftFeat &) = default;
};

}  // namespace fswth
