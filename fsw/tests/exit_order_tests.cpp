// Exit order of the solver registry (game/ragdoll.cpp): a static made before the first solver and holding solvers
// made later (CPropManager::Get's weapons with their dropped bodies) is destroyed at exit after the registry would be
// if the registry were an ordinary function-local static. Each body's ~SolverRegistry then erased itself from freed
// memory and the shifted entries overwrote the freed block's heap links: glibc aborted later ("corrupted
// double-linked list") in the shipped 0.1.0 build after every mission. The registry must outlive every solver.
// A plain run rarely shows the damage; ctest also runs this under valgrind (exit_order_memcheck) when it is
// installed, and an ASan build reports it directly.
#include <cstdio>
#include <memory>
#include <vector>

#include "game/ragdoll.h"

using fsw::game::CRagdoll;

namespace {
std::vector<std::unique_ptr<CRagdoll>>& Owner() {
    static std::vector<std::unique_ptr<CRagdoll>> bodies;
    return bodies;
}
}  // namespace

int main() {
    Owner();  // constructed before any solver exists, so it is destroyed after anything made later
    for (int i = 0; i < 300; ++i) Owner().push_back(std::make_unique<CRagdoll>());
    std::vector<CRagdoll> scratch(40);  // some solvers that go away before exit
    scratch.clear();
    std::printf("exit_order_tests: %zu bodies left for exit\n", Owner().size());
    return 0;
}
