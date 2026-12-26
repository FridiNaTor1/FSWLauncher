#pragma once
#include <functional>

// What Android gives a program only when its player agrees. Everywhere else it has it already.
namespace fsw::platform {
bool allowed(const char* permission);  // asks nobody
// Asks the player, unless he has agreed before, on a thread that waits for him and then calls `answer`.
void ask(const char* permission, std::function<void(bool)> answer);
}
