#pragma once
// Ten Hammers' sound banks: XACT banks as in FSW's Xbox version (engine/import/xbox/xact.h), with cues named by CRC.
//   level paks: SOUND_BANK records {CRC of the name, size, data} (RegisterSoundBanks 0x6991c0; size 0: skipped)
//   .cin, .cam: a wave bank and a sound bank each
//   Audio/*.xwb: the wave banks the sound banks name ("<name>.xwb")
#include <functional>
#include <string>
#include <vector>

#include "import/wld.h"
#include "import/xbox/xact.h"

namespace fswth::import {
struct PakSoundBank { uint32_t nameCrc; Bytes data; };
bool ReadPakSoundBanks(const WldPak& pak, std::vector<PakSoundBank>& out, std::string* error = nullptr);
// CSoundBank::GenerateCueTable 0x5bf8e0: a bank's cues are named "<bank>::<cue>", or its name table is "CRC" and the list
// of the CRCs. `crcName`: the CRC the bank was registered with. `wave`: SoundBankOptions::wave.
bool ReadSoundBank(Bytes file, uint32_t crcName, const std::function<uint32_t(unsigned bank, unsigned wave)>& wave,
                   fsw::import::xbox::SoundBank& out, std::string* error = nullptr);
}  // namespace fswth::import
