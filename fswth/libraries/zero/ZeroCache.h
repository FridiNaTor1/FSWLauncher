#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTree.h"

namespace fswth {

// Shared items by name; the cache holds one reference to each.
template <typename T>
class ZeroBaseCache : public ZeroTree<T *, CRC> {
public:
    ZeroBaseCache() { lastError[0] = 0; }
    ~ZeroBaseCache() override { ZeroBaseCache::Flush(); }
    // A missing item is created and kept, but the call still returns null: only the next one finds it.
    virtual T *UseItem(CRC name) {
        if (auto *n = this->Find(name)) {
            n->info->AddRef();
            return n->info;
        }
        T *item = new T(name);
        this->Insert(item, name);
        item->AddRef();
        lastError[0] = 0;
        return nullptr;
    }
    virtual void AddItem(CRC crc, T *item) {
        if (this->Find(crc))
            return;
        item->AddRef();
        this->Insert(item, crc);
    }
    virtual bool ReplaceItem(CRC crc, T *pOldItem, T *pNewItem) {
        auto *n = this->Find(crc);
        if (!n || n->info != pOldItem)
            return false;
        n->info = pNewItem;
        pNewItem->AddRef();
        pOldItem->Release();
        return true;
    }
    virtual T *FindItem(CRC crc) const {
        auto *n = this->Find(crc);
        return n ? n->info : nullptr;
    }
    virtual void EvictItem(CRC crc) {
        if (auto *n = this->Find(crc)) {
            n->info->Release();
            this->Remove(n);
        }
    }
    virtual void Flush() {
        while (auto *n = this->Minimum()) {
            n->info->Release();
            this->Remove(n);
        }
    }
    const char *LastError() const { return lastError; }

    char lastError[256];
};

template <typename T, typename D>
class ZeroCache : public ZeroBaseCache<T> {
public:
    using ZeroBaseCache<T>::UseItem;
    virtual T *UseItem(CRC name, D *) {
        auto *n = this->Find(name);
        if (!n)
            return nullptr;
        n->info->AddRef();
        return n->info;
    }
};

}  // namespace fswth
