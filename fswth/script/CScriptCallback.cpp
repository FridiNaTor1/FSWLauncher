#include "fswth/script/CScriptCallback.h"

#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

CScriptInstanceCallback::CScriptInstanceCallback(CScriptCallback *pCallback) : _pCallback(pCallback) {}

bool CScriptInstanceCallback::Process() {
    return false;
}

CScriptCallback::CScriptCallback(CRC crcFunc) : _crcFunc(crcFunc) {}

CRC CScriptCallback::GetFuncCRC() const {
    return _crcFunc;
}

CRC CScriptInstanceCallback::GetFuncCRC() const {
    return _pCallback->GetFuncCRC();
}

}  // namespace fswth
