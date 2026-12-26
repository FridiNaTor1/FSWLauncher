#pragma once
// "Shell.mbk" (CMenuAnimation::Init 0x58a0a0, fsw/ui/menueffects/cbackgroundanim.cpp): the menu's moving background.
// MenuAnimHeader, CImageItem[], the items' CImageKey[] one after the other, CTransitionKey[], CSoundKey[].
#include <string>
#include <vector>

#include "import/records.h"

namespace fswth::import {
struct MenuAnimation {
    struct Item { CImageItem record; std::vector<CImageKey> keys; };
    int duration = 0;  // thirtieths of a second
    std::vector<Item> items;
    std::vector<CTransitionKey> transitions;
    std::vector<CSoundKey> sounds;
    bool read(fsw::import::xbox::Bytes file, std::string* error = nullptr);
};
}  // namespace fswth::import
