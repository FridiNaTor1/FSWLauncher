#include "gog.h"
#include "pc_manifest.h"
#include "platform/sha256.h"
#include <cstdlib>
#include <iostream>

int main() {
    using namespace fsw::install;
    const char* path = std::getenv("FSW_TEST_GOG");
    if (!path || !*path) return 77;
    GogArchive archive;
    if (!archive.open(path, kPcFiles)) return 1;
    if (archive.begin(std::size(kPcFiles))) return 2;
    std::vector<uint8_t> buffer(100003);
    size_t index = 0;
    for (const auto& f : kPcFiles) {
        std::cout << f.path << " " << f.size << std::endl;
        if (!archive.begin(index++)) return 3;
        fsw::Sha256 hash;
        for (uint64_t left = f.size; left;) {
            size_t n = std::min<uint64_t>(left, buffer.size());
            if (!archive.read({buffer.data(), n})) return 4;
            hash.update(buffer.data(), n);
            left -= n;
        }
        if (hash.hex() != f.sha256 || archive.read(buffer)) return 5;
    }
    std::cout << index << " files matched SHA-256\n";
}
