#pragma once
#include "fswth/fwd.h"

namespace fswth {

void ProcessScope(FScope *fScope, void (*handlerFunc)(FScope *));
bool ProcessConfig(const char *fileName, void (*handlerFunc)(FScope *), bool isRequired);

}  // namespace fswth
