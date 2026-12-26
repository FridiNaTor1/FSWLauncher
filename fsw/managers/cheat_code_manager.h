#pragma once

#include "interface/crc.h"
#include "main/settings.h"

// Session state survives shell-to-mission reboots. Bonus unlocks belong to the profile.
class CCheatCodeManager {
public:
    enum TCheats : uint32_t {
        Chapters = 1, Training = 2, IronMan = 8, Cloak = 0x10, EnemyGPS = 0x20,
        NoEnemyCover = 0x40, InfiniteRounds = 0x80, RocketArena = 0x100, BigHeads = 0x200
    };
    enum class Result { Invalid, Accepted, UnlockBonuses };

    static CCheatCodeManager* Get() {
        static CCheatCodeManager manager;
        return &manager;
    }

    // The debug menu shows the selected bits even when the current level suppresses them.
    bool Selected(uint32_t mask) const { return (flags & mask) == mask; }
    void SetSelected(uint32_t mask, bool selected) {
        if (selected) flags |= mask;
        else flags &= ~mask;
    }
    // Developer-only display overrides. Neither is a bit in the PAL manager.
    bool previewBonuses = false;
    bool noEffectSelected = false;

    // ApplyCheatStr 0x1d6a68. Repeated entries accumulate and never toggle off.
    Result ApplyCheatStr(const char* text) {
        switch (CalcLowerCRC(text)) {
        case 0x00497326: flags |= Chapters | Training; break;
        case 0xfadd0962: flags |= IronMan; break;
        case 0x8ac80283: flags |= Cloak; break;
        case 0x0b9ad065: flags |= EnemyGPS; break;
        case 0xfacd09e2: flags |= NoEnemyCover; break;
        case 0x8ddd28c8: flags |= InfiniteRounds; break;  // MERCENARIES
        case 0xd8d2fda0: flags |= RocketArena; break;
        case 0x7fc9df04: flags |= BigHeads; break;
        case 0x406b3328: return Result::UnlockBonuses;
        case 0x8c6c64a3: break;  // HA2P1PY9TUR5TLE, Xbox Army version, no effect on PAL
        default: return Result::Invalid;
        }
        return Result::Accepted;
    }

    // IsCheatSet 0x1d6c20. The replay multiplayer bit is always clear in supported solo recordings.
    bool IsCheatSet(TCheats cheat) const {
        if (!(flags & cheat)) return false;
        if (cheat == Chapters || cheat == IronMan) return true;
        const auto* settings = CSettings::Get();
        return settings->soloFlag && settings->levelCRC != CSettings::s_TrainingCRC;
    }

private:
    uint32_t flags = 0;
};
