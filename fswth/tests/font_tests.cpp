// The sharp fonts (libraries/menu/controls/SharpFont.h) for the fonts of an installed copy: the letters are those of the
// original, at any size, and copies with other drawings of a font get the ones all others have.
//   th_font_tests [install ...]      without: FSW_TEST_TH_INSTALL
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "fswth/import/ps2disc.h"
#include "fswth/import/wld.h"
#include "fswth/libraries/menu/controls/SharpFont.h"

using namespace fswth;

static int g_failures;

static void Expect(bool bRight, const std::string &font, const char *what, double value) {
    if (bRight)
        return;
    std::printf("%s: %s %g\n", font.c_str(), what, value);
    g_failures++;
}

static bool CheckInstall(const char *install) {
    import::WldPak pak;
    const std::vector<uint8_t> bytes = import::ReadInstalled(install, "chapters/shell.pak");
    if (bytes.empty() || !pak.load(bytes, nullptr))
        return false;
    for (const char *name : {"Console", "BookAntiguaBold12", "BookAntiguaBold14", "MyriadWebBold12", "MyriadWebBold14"})
        for (const char *wide : {"", "w"}) {
            const std::string file = std::string(name) + wide;
            std::string lower = file + ".fnt";
            for (char &c : lower)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            const auto *data = pak.findFile(lower);
            import::UIFont font;
            if (!data || !font.read(data->data)) {
                Expect(false, file, "can't be read", 0);
                continue;
            }
            const fsw::outline::Face *const pFace = sharp_font::FindFace(CRC(name));
            if (!pFace) {
                Expect(false, file, "has no outline font", 0);
                continue;
            }
            const bool bWide = *wide != 0;  // the port has no use for those: for a picture that is stretched afterwards
            const auto own = bWide ? std::nullopt : sharp_font::Remake(font, CRC(name));
            if (own) {
                Expect(own->chars.size() == font.chars.size(), file, "characters", static_cast<double>(own->chars.size()));
                Expect(!sharp_font::Remake(*own, CRC(name)), file, "is made anew twice", 0);
                font = *own;
            }
            // A texture coordinate has 16 bits: half a pixel past the right edge it is that of the left one
            for (const import::UIFont::Char &c : font.chars)
                Expect(c.x + c.width < font.bmpWidth, file, "a character ends at the picture's edge", c.code);
            for (const float scale : {1.5f, 2.25f, 4.5f}) {
                const sharp_font::Picture picture = sharp_font::Draw(font, *pFace, scale);
                Expect(picture.width == static_cast<int>(static_cast<float>(font.bmpWidth) * scale), file, "width", picture.width);
                Expect(picture.likeness > (bWide ? 0.85f : 0.95f), file, "likeness", static_cast<double>(picture.likeness));
                Expect(picture.outline > picture.bitmap, file, "characters from the outline font", picture.outline);
                if (scale == 2.25f)
                    std::printf("%-20s %s likeness %.3f, %d characters drawn, %d the original's\n", file.c_str(), own ? "made anew," : "",
                            static_cast<double>(picture.likeness), picture.outline, picture.bitmap);
            }
        }
    return true;
}

int main(int argc, char **argv) {
    std::vector<const char *> installs(argv + 1, argv + argc);
    if (const char *install = std::getenv("FSW_TEST_TH_INSTALL"); install && installs.empty())
        installs.push_back(install);
    bool bAny = false;
    for (const char *install : installs)
        bAny |= CheckInstall(install);
    if (!bAny) {
        std::puts("skipped: no install (FSW_TEST_TH_INSTALL)");
        return 77;
    }
    return g_failures != 0;
}
