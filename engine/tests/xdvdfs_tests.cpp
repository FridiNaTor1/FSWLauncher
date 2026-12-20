#include "platform/iso9660.h"
#include <cstring>
#include <iostream>
using namespace fsw::iso;

int main(int argc, char** argv) {
    Volume v;
    for (uint64_t start : {0ull, 0x18300000ull}) {
        std::vector<uint8_t> data(36 * kSector);
        auto* d = data.data() + 32 * kSector;
        for (int i : {0, 2028}) std::memcpy(d + i, "MICROSOFT*XBOX*MEDIA", 20);
        d[20] = 33;
        d[24] = 40;
        auto* root = d + kSector;
        root[2] = 5;
        root[4] = 34;
        root[8] = 20;
        root[12] = 16;
        root[13] = root[33] = 1;
        root[14] = 'A';
        root[34] = 'B';
        auto* file = root + kSector;
        file[4] = 35;
        file[8] = file[13] = 1;
        file[14] = 'C';
        file[kSector] = 42;
        auto load = [&](uint64_t pos, void* out, size_t n) {
            if (pos < start || pos - start > data.size() || n > data.size() - (pos - start)) return false;
            std::memcpy(out, data.data() + (pos - start), n);
            return true;
        };
        auto parse = [&] { return v.loadXbox(load, start + data.size()); };
        std::string s;
        if (!parse() || !v.find("b") || !v.find("a/c") ||
            !Volume::readWhole(load, *v.find("A/C"), s) || s != "*") return 1;
        root[20] = 5;
        if (parse() || v.valid()) return 2;
        root[20] = 0;
        file[14] = '/';
        if (parse()) return 3;
        file[14] = 'C';
        file[4] = 36;
        if (parse()) return 4;
        file[4] = 35;
        root[4] = 33;
        if (parse()) return 5;
    }
    for (int i = 1; i < argc; ++i) {
        ImageFile image;
        if (!image.open(argv[i]) || !v.loadXbox(image.reader(), image.size())) return 6;
        for (auto& e : v.entries()) if (!e.directory) std::cout << e.path << " " << e.size << "\n";
    }
}
