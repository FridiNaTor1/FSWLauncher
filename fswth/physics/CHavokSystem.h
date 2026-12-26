#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

namespace CHavokSystem {

void Setup();
void Cleanup();

}  // namespace CHavokSystem

class CHavokError {  // was: hkDefaultError
public:
    CHavokError();
    virtual void message(hkError::Message m, int id, const char *description, const char *file, int line);
};

}  // namespace fswth
