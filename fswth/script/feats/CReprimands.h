#pragma once
#include "fswth/fwd.h"
#include "fswth/script/feats/CFeat.h"

namespace fswth {

class CCivKiller : public CFeat {
public:
    CCivKiller(const CCivKiller &) = default;
    CCivKiller();
    virtual ~CCivKiller();
    virtual void SearchForFeat(CScoreTarget *pTarget) override;
    CCivKiller &operator=(const CCivKiller &) = default;
};

class CTeamKiller : public CFeat {
public:
    CTeamKiller(const CTeamKiller &) = default;
    CTeamKiller();
    virtual ~CTeamKiller();
    virtual void SearchForFeat(CScoreTarget *pTarget) override;
    CTeamKiller &operator=(const CTeamKiller &) = default;
};

class CPwned : public CFeat {
public:
    CPwned(const CPwned &) = default;
    CPwned();
    virtual ~CPwned();
    virtual void SearchForFeat(CScoreTarget *pTarget) override;
    CPwned &operator=(const CPwned &) = default;
};

}  // namespace fswth
