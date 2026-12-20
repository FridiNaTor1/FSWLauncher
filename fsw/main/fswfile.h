#pragma once
// FSW's file layer over FSW.BLT (C:/FSW/FSW/Main/Main.cpp, LoadPAK.cpp), ported from SLES_531.14:
//   FindFSWFile 0x16c970: a game path -> member number in FSW.BLT. Opens FSW.BLT once (MMI::FSW_Ptr 0x528770 with
//     MMI::FSW_Procs 0x4fd088), loads member 0 (a VarStrings list of file names) and compares the path's file name
//     (after the last '/' or '\') with each, ignoring case; name i is member i + 1 of group 0. 0 = not in FSW.BLT
//     (or no FSW.BLT): the caller reads a plain file instead.
//   FSWFILE::Open 0x16cae8: FindFSWFile, then MMI::MMIFILE::Open on the member with a 0x8000-byte buffer
//     (FSWFILE_Buf 0x528858), else MMI::MMIFILE::Open on the plain file.
// RunLevel 0x16d170 reads `sndata.bin` and the chapter DLLs `chapdlls/<name>.rel` this way; the level data
// (`<level>.pak`, `.ptr`, `.lm`) and the sound banks (`*.mma`) are in FSW.BLT too.
// The original prints which source it uses ("Reading '%s' from FSW.BLT member #%d", "Reading regular file ...",
// "No FSW.BLT found, using regular files."); the port does not.
#include <cstdint>

#include "bolt/bolt.h"
#include "bolt/mmifile.h"

namespace MMI {
extern BOLTLib* FSW_Ptr;          // FSW.BLT, opened by the first FindFSWFile
extern const BOLTProcs FSW_Procs;  // the generic loaders (VarStrings and StreamFile entries; see bolt.h)
}  // namespace MMI

int FindFSWFile(const char* path);

// FSW.BLT's BOLT header (the archive opened as FindFSWFile opens it); null without one. Its date bytes are the build of
// the program the archive was made with (and whose .data / .sdata / SN symbol table it carries as fswobj.bin,
// fswsobj.bin, sndata.bin): 03/22/05 for the PAL review build, 04/21/05 for the PAL retail disc (notes/RE.md
// "PAL retail vs review build"). The game itself never reads them.
const MMI::BOLTHeader* FSWBLTHeader();

// Forgets FSW.BLT (closes it, clears the name list and the "no FSW.BLT" state), so the next FindFSWFile opens it again
// from the current MMI::GetBOLTPath(). The original never closes it; for tests and tools that change the data folder.
void ResetFSWFileSystem();

class FSWFILE : public MMI::MMIFILE {
public:
    static constexpr int kBufferSize = 0x8000;  // FSWFILE_Buf
    bool Open(const char* name, const char* mode);
};
