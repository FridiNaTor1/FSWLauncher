#include "fswth/main/Messages.h"

namespace fswth {

MGetEntity::MGetEntity()
    : pObject(nullptr) {
}

MGetScript::MGetScript()
    : pObject(nullptr) {
}

MSoldierFireOrder::MSoldierFireOrder()
    : _pCore(nullptr), _OrderType(SOLDIER_REORIENT) {
}

}  // namespace fswth
