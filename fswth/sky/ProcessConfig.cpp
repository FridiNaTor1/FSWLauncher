#include "fswth/sky/ProcessConfig.h"

#include "fswth/effects/FScope.h"
#include "fswth/effects/PTree.h"

namespace fswth {

void ProcessScope(FScope *fScope, void (*handlerFunc)(FScope *)) {
    while (FScope *function = fScope->NextFunction())
        handlerFunc(function);
}

bool ProcessConfig(const char *fileName, void (*handlerFunc)(FScope *), bool isRequired) {
    PTree tree;
    if (!tree.AddFile(fileName))
        return false;
    ProcessScope(tree.GetGlobalScope(), handlerFunc);
    return true;
}

}  // namespace fswth
