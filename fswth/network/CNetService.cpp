#include "fswth/network/CNetService.h"

#include "fswth/network/CLiveManager.h"

namespace fswth {

CNetService &CNetService::Get() {
    return CLiveManager::Get();
}

CNetService::CNetService() = default;

CNetService::~CNetService() = default;

}  // namespace fswth
