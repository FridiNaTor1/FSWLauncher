#include "fswth/script/triggers/CExpressionTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CDifficultyTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"

namespace fswth {

CTrigger CExpressionTrigger::CreateTrigger(const CRC *pExpressions, bool bSticky, bool bEasy, bool bHard, bool bCheat) {
    // The names in postfix order, 0 ends them. An expression that does not come out right gives an empty trigger.
    constexpr int depth = 32;
    CExpression *stack[depth] = {};
    int count = 0;
    const CRC andName("&"), orName("|"), notName("!");
    const auto push = [&](CExpression *pExp) {
        stack[count++] = pExp;
        pExp->AddPassiveRef();
    };
    for (; pExpressions->GetCRC(); pExpressions++) {
        const CRC name = *pExpressions;
        if (name == andName || name == orName) {
            if (count < 2)
                return CTrigger();
            CExpression *pLeft = stack[--count], *pRight = stack[--count];
            if (name == andName)
                push(new CExpAnd(pLeft, pRight));
            else
                push(new CExpOr(pLeft, pRight));
            pLeft->RemPassiveRef();
            pRight->RemPassiveRef();
        } else if (name == notName) {
            if (count < 1)
                return CTrigger();
            CExpression *pArg = stack[--count];
            push(new CExpNot(pArg));
            pArg->RemPassiveRef();
        } else {
            if (count >= depth)
                return CTrigger();
            const CTrigger trigger = CScriptManager::Get().CreateTrigger(name);
            CExpression *pExp = trigger.GetExpression();
            const CRC type = pExp->GetTypeID();
            if (type != CExpAnd::_crcTrigger && type != CExpOr::_crcTrigger && type != CExpNot::_crcTrigger &&
                    type != CManualTrigger::_crcTrigger && !pExp->IsUpdated())
                pExp->Set(pExp->Update(0.0f));
            push(pExp);
        }
    }
    if (count != 1)
        return CTrigger();
    CExpression *pExp = stack[0];
    if (bEasy != bHard || bHard != bCheat) {
        const CTrigger difficulty = CDifficultyTrigger::CreateTrigger(bEasy, bHard, bCheat);
        CExpression *pBoth = new CExpAnd(difficulty.GetExpression(), pExp);
        pBoth->AddPassiveRef();
        pExp->RemPassiveRef();
        pExp = pBoth;
    }
    pExp->SetSticky(bSticky);
    const CTrigger result(pExp);
    pExp->RemPassiveRef();
    return result;
}

}  // namespace fswth
