#include "fswth/ui/manager/CBonusManager.h"

#include <bit>
#include <cstring>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/runtime/strings.h"

namespace fswth {

const int CBonusManager::MAX_BONUSCOUNT = 24;

CBonusManager &CBonusManager::Get() {
    static CBonusManager g_bonusManager;
    return g_bonusManager;
}

bool CBonusManager::Init() {
    *this = CBonusManager();
    return Read();
}

// Three lines each: the text keys of the name and the description, and the movie
bool CBonusManager::Read() {
    ZeroFile file("bonus.dat", "rt");
    if (file.Size() < 0)
        return false;
    const auto line = [&](char (&text)[256]) {
        text[0] = 0;
        file.Gets(text, 256);
        text[std::strcspn(text, "\r\n")] = 0;
    };
    while (!file.Eof() && _count < 24) {
        CBonus &entry = _bonus[_count];
        char text[256];
        line(text);
        entry._diplayName = CRC(text);
        line(text);
        entry._displayDescription = CRC(text);
        line(text);
        str::Copy(entry._movieName, text, sizeof entry._movieName);
        _count++;
    }
    return true;
}

uint32_t CBonusManager::GetCount() const {
    return _count;
}

const CBonus &CBonusManager::GetBonus(uint32_t index) const {
    return _bonus[index < _count ? index : 0];
}

const CBonus &CBonusManager::GetBonus(CRC name) const {
    for (uint32_t i = 0; i < _count; i++)
        if (_bonus[i]._diplayName == name)
            return _bonus[i];
    return _bonus[0];
}

int CBonusManager::GetBonusIdx(const char *name) const {
    for (uint32_t i = 0; i < _count; i++)
        if (!str::CompareNoCase(_bonus[i]._movieName, name))
            return i;
    return 0;
}

int CBonusManager::GetNumUnlockedBonuses() const {
    return std::popcount(CProfileManager::Get()._currentProfile._unlockedBonuses & ((1ull << _count) - 1));
}

const CBonus &CBonusManager::GetUnlockedBonus(int iUnlockedBonus) const {
    for (uint32_t i = 0; i < _count; i++)
        if (CProfileManager::Get()._currentProfile._unlockedBonuses & 1u << i && iUnlockedBonus-- == 0)
            return _bonus[i];
    return _bonus[0];
}

CBonusManager::CBonusManager() : _bonus(), _count(0) {}

}  // namespace fswth
