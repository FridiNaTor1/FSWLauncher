#include "fswth/libraries/input/InputProperties.h"


namespace fswth {

// Milliseconds before a held button repeats, and between repeats
static const int s_DefaultProperty[INPUT_PROPERTY_COUNT] = {250, 125};
static int s_InputProperty[INPUT_PROPERTY_COUNT];

void InputProperty::Init() {
    s_InputProperty[INPUT_PROPERTY_REPEAT_DELAY] = s_DefaultProperty[INPUT_PROPERTY_REPEAT_DELAY];
    s_InputProperty[INPUT_PROPERTY_REPEAT_INTERVAL] = s_DefaultProperty[INPUT_PROPERTY_REPEAT_INTERVAL];
}

void InputProperty::Set(InputPropertyID Property, int Value) {
    s_InputProperty[Property] = Value;
}

int InputProperty::Get(InputPropertyID Property) {
    return s_InputProperty[Property];
}

}  // namespace fswth
