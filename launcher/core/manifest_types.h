#pragma once
// The shape of an install manifest: hashes and sizes only, never data.
#include <cstdint>

namespace fsw::install {
struct ManifestFile {
    const char* path;    // path on the disc and in the install folder ("BOLT/FSWAUDIO.BLT")
    uint64_t size;       // bytes
    const char* sha256;  // lowercase hex
};
struct DiscIdentity {
    const char* bootFile;       // SYSTEM.CNF BOOT2 file ("SLES_531.14")
    const char* serial;         // "SLES-53114"
    const char* title;          // for messages
    const char* systemCnfSha256;
    uint32_t volumeBlocks;      // ISO 9660 volume space size (sectors) of the dump the manifest was made from (information)
};
}  // namespace fsw::install
