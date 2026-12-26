#include "fswth/main/CApplicationContext.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/main/CApplicationManager.h"

namespace fswth {

CApplicationContext::CApplicationContext(CRC contextName) : _contextName(contextName) {
    CApplicationManager::Get().RegisterContext(this);
}

CApplicationContext::~CApplicationContext() {
}

CRC CApplicationContext::GetName() const {
    return _contextName;
}

}  // namespace fswth
