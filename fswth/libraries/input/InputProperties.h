#pragma once
#include "fswth/fwd.h"

namespace fswth {

namespace InputProperty {

void Init();
void Set(InputPropertyID Property, int Value);
int Get(InputPropertyID Property);

}  // namespace InputProperty

enum InputPropertyID : int {
    INPUT_PROPERTY_REPEAT_DELAY, INPUT_PROPERTY_REPEAT_INTERVAL, INPUT_PROPERTY_COUNT,
};

}  // namespace fswth
