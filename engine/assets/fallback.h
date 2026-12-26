#pragma once

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace fsw::assets {

// Last lookup in the asset index during one import. Mounted mods win. Keeping
// this local to the importing thread also confines hashing to that import.
class ScopedAssetFallback {
public:
    using Lookup = std::function<std::vector<uint8_t>(const uint8_t*)>;
    ScopedAssetFallback(uint32_t kind, Lookup lookup) : kind_(kind), lookup_(std::move(lookup)), previous_(current_) {
        current_ = this;
    }
    ~ScopedAssetFallback() { current_ = previous_; }
    ScopedAssetFallback(const ScopedAssetFallback&) = delete;
    ScopedAssetFallback& operator=(const ScopedAssetFallback&) = delete;

    static const Lookup* For(uint32_t kind) {
        for (auto* f = current_; f; f = f->previous_)
            if (kind == f->kind_) return &f->lookup_;
        return nullptr;
    }

private:
    uint32_t kind_;
    Lookup lookup_;
    ScopedAssetFallback* previous_;
    static inline thread_local ScopedAssetFallback* current_ = nullptr;
};

}  // namespace fsw::assets
