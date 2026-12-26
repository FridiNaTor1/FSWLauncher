#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CReplacements : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CReplacements();
    virtual ~CReplacements();
    virtual void ParseLine(const char *sToken, char *buf) override;
    static CReplacements *FindReplacements(CRC);
    CRC GetFactionName();
    CRC GetGroupName();
    bool CanReplace();

    CRC _cFaction;
    CRC _cGroup;
    static ZeroList<CReplacements *> s_ReplacementsList;
};

}  // namespace fswth
