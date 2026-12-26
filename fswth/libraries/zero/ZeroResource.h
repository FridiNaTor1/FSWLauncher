#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTree.h"

namespace fswth {

// File loaders by extension
template <typename T>
class ResourceLoader : public ZeroTree<T, CRC> {
public:
    bool AddResourceLoader(const T &driver) { return this->Insert(driver, CRC(driver.ext)) != nullptr; }
    T *FindLoader(const char *Ext) {
        auto *n = this->Find(CRC(Ext));
        return n ? &n->info : nullptr;
    }
    bool UpdateResourceLoader(const T &driver) {
        T *found = FindLoader(driver.ext);
        if (found)
            *found = driver;
        return found != nullptr;
    }
};

}  // namespace fswth
