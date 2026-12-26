#include "fswth/ui/manager/CBattleDrillsManager.h"

#include <cstdio>
#include <cstring>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/loadsave/CProfile.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/strings.h"

namespace fswth {

const int CBattleDrillsManager::MAX_DRILLCOUNT = 32;
CBattleDrillsManager g_battledrillsManager;

CBattleDrillsManager &CBattleDrillsManager::Get() {
    return g_battledrillsManager;
}

bool CBattleDrillsManager::Init() {
    *this = CBattleDrillsManager();
    return Read();
}

// Three lines each: the text keys of the name and the description, and the movie
bool CBattleDrillsManager::Read() {
    const bool pc = ZeroFile("battledrills.dat", "rt").Size() < 0;
    ZeroFile file(pc ? "battledrills_PC.dat" : "battledrills.dat", "rt");
    if (file.Size() < 0)
        return false;
    const auto line = [&](char (&text)[256]) {
        text[0] = 0;
        file.Gets(text, 256);
        text[std::strcspn(text, "\r\n")] = 0;
    };
    while (!file.Eof() && _count < 32) {
        CBattleDrill &entry = _battleDrills[_count];
        char text[256];
        line(text);
        entry._diplayName = CRC(text);
        line(text);
        entry._displayDescription = CRC(text);
        line(text);
        str::Copy(entry._movieName, text, sizeof entry._movieName);
        if (!g_defaultGore && CRC(entry._movieName) == 0x5d78984e)
            continue;  // too bloody
        if (!IsShown(entry._movieName))
            continue;
        // The PS2's Europe and Germany have no 16 in this list, though the disc has its film and its texts
        if (!str::CompareNoCase(entry._movieName, "battledrill_17") && _count && _count + 1 < 32 &&
                !str::CompareNoCase(_battleDrills[_count - 1]._movieName, "battledrill_15") && !AsOriginal()) {
            _battleDrills[_count + 1] = entry;
            entry._diplayName = CRC("UI.BattleDrills.Drill16");
            entry._displayDescription = CRC("UI.BattleDrills.Description16");
            str::Copy(entry._movieName, "battledrill_16", sizeof entry._movieName);
            _count++;
        }
        _count++;
    }
    return true;
}

// The films 20 to 25 are on the Xbox only, and the PC's program shows the first one in their place. So does the port on
// every copy, and its list is the one of the PC and the PS2.
bool CBattleDrillsManager::IsShown(const char *movie) {
    int number = 0;
    return AsOriginal() || std::sscanf(movie, "%*[^0-9]%d", &number) != 1 || number < 20 || number > 25;
}

void CBattleDrillsManager::Cleanup() {
    *this = CBattleDrillsManager();
}

uint32_t CBattleDrillsManager::GetCount() const {
    return _count;
}

const CBattleDrill &CBattleDrillsManager::GetDrill(uint32_t index) const {
    return _battleDrills[index < _count ? index : 0];
}

const CBattleDrill &CBattleDrillsManager::GetDrill(CRC name) const {
    for (uint32_t i = 0; i < _count; i++)
        if (_battleDrills[i]._diplayName == name)
            return _battleDrills[i];
    return _battleDrills[0];
}

CBattleDrillsManager::CBattleDrillsManager() : _battleDrills(), _count(0) {}

}  // namespace fswth
