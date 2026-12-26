#include "fswth/network/CNetFacade.h"

#include "fswth/network/CNetManager.h"
#include "fswth/runtime/unported.h"

namespace fswth {

void CNetFacade::ConvertIP(in_addr &inAddr) {
    UNPORTED("CNetFacade::ConvertIP");  // no caller in the original
}

bool CNetFacade::WasIKicked() {
    return CNetManager::Get()._wasIKicked;
}

}  // namespace fswth
