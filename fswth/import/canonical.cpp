#include "import/canonical.h"

#include "import/corrections.h"
#include "import/leveldata.h"
#include "import/menu.h"
#include "import/menu_pages.h"
#include "import/simulation.h"
#include "import/wld.h"
#include "interface/crc.h"

#include <bit>
#include <cstddef>
#include <cstdio>
#include <iterator>

namespace fswth::import {
namespace {
// The PC's and the PS2's pages become the Xbox's
void Menus(WldPak& pak) {
    const uint32_t name = CalcLowerCRC("menu.ui");
    const WldPak::File* file = pak.findFile(name);
    MenuFile menus;
    if (!file || !menus.read(file->data) || !(menus.pc || pak.ps2())) return;
    StandardPages(menus, !pak.shell());
    const auto fit = [&](MenuControl& c, const auto& self) -> void {
        // A PC has no picture of a console's controller
        std::erase_if(c.children, [&](const MenuControl& k) {
            return k.type == MenuControl::Image && !k.texture.empty() && pak.findSurface(CalcLowerCRC(k.texture.c_str())) < 0;
        });
        // The PS2's title fills its picture, the others' has room around it
        const uint32_t title = CalcLowerCRC("SHL_STARTMENU_LOGO");
        fsw::render::TextureImage image;
        if (c.type == MenuControl::Image && CalcLowerCRC(c.texture.c_str()) == title) {
            const int surface = pak.findSurface(title), texture = surface < 0 ? -1 : pak.surfaceTexture(uint32_t(surface));
            if (texture >= 0 && pak.decodeTexture(uint32_t(texture), image) && image.width == 2 * image.height)
                c.useDimensions = true, c.width = 424, c.height = 135;
        }
        for (MenuControl& k : c.children) self(k, self);
    };
    for (MenuControl& m : menus.menus) fit(m, fit);
    pak.setFile(name, menus.write());
}

// The PS2's smoke grenade makes a puff half as often, and men see through its smoke in other moments
void Smoke(WldPak& pak) {
    ParticleEffects effects;
    if (!pak.ps2() || !effects.read(pak)) return;
    const std::vector<uint32_t> emitters = effects.smoke();
    static constexpr float kEvery[] = {0.5f, 0.5f, 5 / 6.0f, 2 / 3.0f, 2 / 3.0f, 0.2f};  // seconds
    if (emitters.size() != std::size(kEvery)) return;
    const auto write = [&](size_t emitter, size_t member, float value) {
        pak.write(uint32_t(pak.table(PSE_DESCRIPTOR) + emitters[emitter] * pak.stride(PSE_DESCRIPTOR) + member), std::bit_cast<uint32_t>(value));
    };
    for (size_t i = 0; i < emitters.size(); ++i) write(i, offsetof(CParticleDesc, _fBirthRate), kEvery[i]);
    write(emitters.size() - 1, offsetof(CParticleDesc, _fLifeTime), 3);  // the cloud at the grenade itself, there for 45
}
}  // namespace

void MakeCanonical(WldPak& pak) {
    Menus(pak);
    Smoke(pak);
    const std::string_view level = LevelName(pak);
    if (level.empty()) return;
    MendLevel(pak, level);
    if (std::string error; !CorrectLevel(pak, level, BuiltInCorrections(), &error))
        std::fprintf(stderr, "%.*s stays as its copy has it, and cannot be played with other copies: %s\n", int(level.size()), level.data(), error.c_str());
    ShowEverything(pak, level);
    pak.setCommonObjects(CommonObjects(pak, level));
}
}  // namespace fswth::import
