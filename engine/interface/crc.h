#pragma once
// The engine's name CRCs (C:/FSW/LIBRARIES/SOURCE/INTERFACE, "InternalCRC"; SLES_531.14 0x420390-0x420c18):
//   CalcCRC 0x4204c8, CalcLowerCRC 0x420560 (bytes) / 0x420608 (C string), CalcStrCRC 0x4206a8, InvertCRC 0x420b38,
//   CalcStrID 0x420bd8, InvertStrID 0x420bf8, InternalCRC::Startup 0x420390.
// A CRC-32 with the polynomial 0x04C11DB7, most significant bit first, no reflection (table at 0x501fa0), init and
// final XOR ~seed / ~ (seed 0: the CRC-32/BZIP2 check value); the "Lower" forms fold A-Z to a-z first (table at
// 0x5023a0: only A-Z change). CalcStrCRC also records the name in an inverse table (sorted CRC -> name) so
// InvertCRC can give the name back (CVideoManager::Create looks video names up that way). For names starting with
// one of the sound-bank prefixes ("Speech::", "Ambient::", "Menu::", "Effects::", "Animation::", "Music::",
// "Weapons::", "Vehicles::", "Materials::", "Complex_ambient::", "CinemaFX::") only the prefix is recorded, as the
// original does to save memory.
// String keys of the LNG text (notes/RE.md, "LNG") are CalcStrCRC values, e.g. "menu.Shell.Profile.SaveProfile".
#include <cstddef>
#include <cstdint>

uint32_t CalcCRC(const void* data, size_t size, uint32_t seed = 0);
uint32_t CalcLowerCRC(const void* data, size_t size, uint32_t seed = 0);
uint32_t CalcLowerCRC(const char* str, uint32_t seed = 0);
uint32_t CalcStrCRC(const char* str, uint32_t seed = 0);
// The name recorded for `crc` by CalcStrCRC, or null.
const char* InvertCRC(uint32_t crc);
// Records `name` for `crc` as CalcStrCRC does (a CRC already recorded keeps its name). The port's debug tools use it
// to name cues known only by CRC (the sound banks hold CRCs) with their bank prefix ("Menu::").
void RecordCRCName(uint32_t crc, const char* name);
inline uint32_t CalcStrID(const char* str, uint32_t seed = 0) { return CalcStrCRC(str, seed); }
inline const char* InvertStrID(uint32_t id) { return InvertCRC(id); }
