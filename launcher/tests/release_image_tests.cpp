// One release's disc image against its manifest: `release_image_tests <release id>` (upgrade.h ids). FSW_TEST_IMAGES
// names the folders with the owner's images (separated by ':', searched with their subfolders). The image is found by
// what checkDisc() recognises, not by its name, and every file of the manifest is hashed from it. Exit 77: no such image.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <vector>

#include "install.h"
#include "interface/asian_font.h"
#include "languages.h"
#include "platform/iso9660.h"
#include "platform/sha256.h"
#include "upgrade.h"

int main(int argc, char** argv) {
    using namespace fsw;
    namespace fs = std::filesystem;
    const auto* release = argc > 1 ? install::releaseById(argv[1]) : nullptr;
    if (!release) return 2;
    const char* folders = std::getenv("FSW_TEST_IMAGES");
    fs::path image;
    std::stringstream list(folders ? folders : "");
    for (std::string folder; image.empty() && std::getline(list, folder, ':');) {
        std::error_code ec;
        std::vector<fs::path> files;
        for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file(ec) && it->path().extension() == ".iso") files.push_back(it->path());
        std::ranges::sort(files);
        for (const auto& f : files) {
            const auto check = install::checkDisc(f);
            if (check.kind == install::DiscCheck::Kind::Supported && &check.dataManifest() == &release->manifest()) image = f;
        }
    }
    if (image.empty()) {
        std::printf("no %s image in FSW_TEST_IMAGES, skipped\n", release->name);
        return 77;
    }
    std::printf("%s: %s\n", release->name, image.string().c_str());
    std::printf("%s\n", install::describe(install::checkDisc(image)).c_str());
    iso::ImageFile file;
    iso::Volume volume;
    std::string error;
    if (!file.open(image, &error)) return 1;
    const auto read = file.reader();
    if (!volume.loadXbox(read, file.size()) && !volume.load(read, &error)) return 1;
    int bad = 0;
    std::vector<uint8_t> buffer(1 << 20);
    for (const auto& f : release->manifest().files) {
        const auto* e = volume.find(f.path);
        Sha256 hash;
        bool ok = e && e->size == f.size;
        for (uint64_t at = 0; ok && at < f.size; at += buffer.size()) {
            const size_t n = size_t(std::min<uint64_t>(buffer.size(), f.size - at));
            ok = iso::Volume::readFile(read, *e, at, buffer.data(), n);
            hash.update(buffer.data(), n);
        }
        if (ok && hash.hex() == f.sha256) continue;
        ++bad;
        std::printf("FAIL %s\n", f.path);
    }
    // The Asian releases' own fonts decode, with the ASCII letters and their language's characters.
    for (const auto& l : install::releaseLanguages(release->manifest())) {
        const auto* e = l.font.empty() ? nullptr : volume.find(l.font);
        if (!e) continue;
        std::string bytes;
        AsianFont font;
        const bool ok = iso::Volume::readWhole(read, *e, bytes, e->size) &&
                        font.Read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
        const auto* a = font.Find('A');
        const auto* own = font.Find(l.folder == "Korean" ? 0xc18c : 0x65e5);  // 소, 日
        auto ink = [&](const AsianFont::Glyph* g) {
            int n = 0;
            for (int y = 0; g && y < g->height; ++y)
                for (int x = 0; x < g->width; ++x) n += font.At(*g, x, y) > 1;
            return n;
        };
        // (a letter's strokes cover part of its box; a wrong texel order gives noise over all of it)
        const bool shaped = a && own && ink(a) > 20 && ink(a) < a->width * a->height / 2 && ink(own) > 40;
        std::printf("%s: %zu characters, %d rows, A %d texels, own %d\n", l.font.c_str(), font.Count(), font.Height(), ink(a), ink(own));
        if (!ok || !shaped) ++bad, std::printf("FAIL %s\n", l.font.c_str());
    }
    std::printf("%zu files, %d bad\n", release->manifest().files.size(), bad);
    return bad ? 1 : 0;
}
