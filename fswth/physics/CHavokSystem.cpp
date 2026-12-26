#include "fswth/physics/CHavokSystem.h"

#include "fswth/runtime/xbox_types.h"

namespace fswth {

CHavokError::CHavokError() {}

void CHavokError::message(hkError::Message m, int id, const char *description, const char *file, int line) {}

// The original library's memory, stack and error handler: ours needs none of them
void CHavokSystem::Setup() {}

void CHavokSystem::Cleanup() {}

}  // namespace fswth
