#include "fswth/ui/menusystem/UpdateFunctionRepository_PC.h"

#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/ui/menusystem/UpdateFunctionRepository.h"

namespace fswth {

CUIDataRegistryObj g_RegistryLANGameUpdate("LANGameUpdate", reinterpret_cast<void *>(LANGameUpdate),
        eRegUpdateFunction);

// Empty in the original, whose page never showed a game. On it HOST GAME, which nobody uses, stands before the line of a game.
void LANGameUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    ListGames(pControl, 2, times);
}

}  // namespace fswth
