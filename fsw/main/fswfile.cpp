// FindFSWFile / FSWFILE::Open, ported from SLES_531.14; see fswfile.h.
#include "main/fswfile.h"

#include <cstring>

#include "import/pc/files.h"
#include "assets/trace.h"

namespace MMI {
BOLTLib* FSW_Ptr = nullptr;
const BOLTProcs FSW_Procs{kDefaultLoadProcs, kDefaultFreeProcs, nullptr, 0, nullptr, 0};
}  // namespace MMI

namespace {
const MMI::BOLTVarStrings* s_names = nullptr;  // DAT_00530858: FSW.BLT member 0
bool s_noFSWBLT = false;                       // DAT_0053085c: FSW.BLT could not be opened

int CompareNoCase(const char* a, const char* b) {  // strcasecmp (ASCII, as the PS2 C library's)
    for (;; ++a, ++b) {
        int ca = static_cast<unsigned char>(*a), cb = static_cast<unsigned char>(*b);
        if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
        if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
        if (ca != cb || ca == 0) return ca - cb;
    }
}
}  // namespace

int FindFSWFile(const char* path) {
    if (!path) return 0;
    const char* name = path;
    if (const char* slash = std::strrchr(path, '/'))
        name = slash + 1;
    else if (const char* back = std::strrchr(path, '\\'))
        name = back + 1;
    if (!s_names) {
        if (!s_noFSWBLT) {
            // a PC / Xbox install: the FSW.BLT of the levels imported from a PS2 install (import/pc/files.h)
            const auto file = fsw::pc::installed() ? fsw::pc::ps2Path("FSW.BLT") : MMI::MakePlatformFilePath("FSW.BLT");
            if (!MMI::OpenBOLTLib(&MMI::FSW_Ptr, MMI::FSW_Procs, file.string()))
                s_noFSWBLT = true;
            else
                s_names = static_cast<const MMI::BOLTVarStrings*>(MMI::GetBOLTMember(MMI::FSW_Ptr, 0));
        }
        if (!s_names) return 0;
    }
    for (int i = 0; i < s_names->count; ++i)
        if (CompareNoCase(name, s_names->str[i]) == 0) return i + 1;
    return 0;
}

const MMI::BOLTHeader* FSWBLTHeader() {
    FindFSWFile("");
    return MMI::FSW_Ptr ? &MMI::FSW_Ptr->header : nullptr;
}

void ResetFSWFileSystem() {
    if (MMI::FSW_Ptr) {
        MMI::FSW_Ptr->refCount = 0;
        MMI::CloseBOLTLib(&MMI::FSW_Ptr);
    }
    s_names = nullptr;
    s_noFSWBLT = false;
}

bool FSWFILE::Open(const char* name, const char* mode) {
    const int member = FindFSWFile(name);
    if (member < 1) {
        const bool ok = MMI::MMIFILE::Open(name, mode);
        FSW_ASSET_TRACE("file", ok, 0, name);
        return ok;
    }
    FSW_ASSET_TRACE("file", 1, uint32_t(member), name);
    // The original passes the shared FSWFILE_Buf; each FSWFILE has its own buffer of the same size here.
    return MMI::MMIFILE::Open(MMI::FSW_Ptr, MMI::BOLTId(0, uint32_t(member)), nullptr, kBufferSize);
}
