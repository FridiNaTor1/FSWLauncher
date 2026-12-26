#include "import/menuanim.h"

namespace fswth::import {
using namespace fsw::import::xbox;

bool MenuAnimation::read(Bytes file, std::string* error) {
    *this = {};
    auto fail = [&](const char* what) {
        if (error) *error = what;
        return false;
    };
    MenuAnimHeader h;
    if (!ReadRecord(file, h) || h._ItemCount < 0 || h._TransitionCount < 0 || h._SoundCount < 0) return fail("not a menu animation");
    duration = h._AnimDuration;
    size_t at = sizeof h;
    auto take = [&](auto& list, int32_t count) {
        using T = typename std::remove_reference_t<decltype(list)>::value_type;
        if (count < 0 || !Fits(file, at, uint64_t(count) * sizeof(T))) return false;
        list.resize(size_t(count));
        if (count) std::memcpy(list.data(), file.data() + at, size_t(count) * sizeof(T));
        at += size_t(count) * sizeof(T);
        return true;
    };
    std::vector<CImageItem> records;
    if (!take(records, h._ItemCount)) return fail("the pictures of the menu animation do not fit");
    for (const CImageItem& r : records) {
        items.push_back({r, {}});
        if (!take(items.back().keys, r._Count)) return fail("the keys of the menu animation do not fit");
    }
    if (!take(transitions, h._TransitionCount) || !take(sounds, h._SoundCount)) return fail("the end of the menu animation is missing");
    for (const CTransitionKey& t : transitions)
        if (t._Effect < 0 || t._Effect > 2 || t._Image1 < 0 || t._Image1 >= h._ItemCount || t._Image2 < 0 || t._Image2 >= h._ItemCount)
            return fail("a transition of the menu animation is wrong");
    return at == file.size() || fail("bytes left over after the menu animation");
}
}  // namespace fswth::import
