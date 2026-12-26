#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class CApplicationContext {
public:
    CApplicationContext(const CApplicationContext &) = default;
    CApplicationContext(CRC);
    virtual ~CApplicationContext();
    CRC GetName() const;
    virtual void Setup() = 0;
    virtual void Shutdown() = 0;
    virtual void Restart() = 0;
    virtual void Update() = 0;
    CApplicationContext &operator=(const CApplicationContext &) = default;

    CRC _contextName;
};

}  // namespace fswth
