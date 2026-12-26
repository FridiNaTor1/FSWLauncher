#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CExpressionTrigger : public CExpression {
public:
    static CTrigger CreateTrigger(const CRC *pExpressions, bool bSticky, bool bEasy, bool bHard, bool bCheat);
};

}  // namespace fswth
