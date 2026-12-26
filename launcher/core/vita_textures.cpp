#include "vita.h"
#include "main/pakview.h"
#include "render/display_list.h"
#include "platform/vita_texture.h"
#include "import/ps2/particle_pak.h"
#include "import/pc/pak.h"
#include "import/pc/scene.h"
#include "import/pc/handheld.h"

namespace fsw::vita {
bool writeTexture(std::ostream& output, unsigned index, const render::TextureImage& image) {
    Texture info;
    info.index = index;
    std::vector<uint8_t> bytes;
    if (!packImage(image, info, bytes)) return false;
    static constexpr char padding[64]{};
    output.write(reinterpret_cast<const char*>(&info), sizeof info);
    output.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return bool(output.write(padding, (64 - bytes.size() % 64) % 64));
}

bool writeHandheldScene(const pc::Pak& pak, std::ostream& geometry, std::ostream& textures,
                        const std::function<bool()>& progress) {
    scene::Scene sc;
    if (!pc::buildScene(pak, sc, false, false).ok) return false;
    if (!writeHandheldGeometry(pak, sc, geometry, progress)) return false;
    auto plan = planPcTextures(pak);
    std::vector<bool> meshTexture(plan.entries.size());
    for (const auto& sm : sc.materials) {
        for (int j = 0; j < sm.surfaceCount; ++j) {
            if (sm.surfaces[j] < 0) continue;
            const int index = pak.surfaceTexture(sm.surfaces[j]);
            if (unsigned(index) >= plan.entries.size()) continue;
            if (sm.combine == render::TextureCombine::Lightmap && j == sm.surfaceCount - 1)
                plan.entries[index].kind = PcTexturePlan::SunMask;
            else meshTexture[index] = true;
        }
    }
    for (size_t i = 0; i < plan.entries.size(); ++i) {
        auto& e = plan.entries[i];
        if (!meshTexture[i] || e.kind != PcTexturePlan::Blocks) continue;
        // Matched surfaces in both chapters: mostly 128-square scenery,
        // 256x128 heads, 512-square largest actor and ground maps. Use the
        // authored mip directly. Keep 2D artwork and overrides unchanged.
        const unsigned w = 1u << ((e.packed >> 20) & 15), h = 1u << ((e.packed >> 24) & 15);
        const unsigned side = std::max(w, h);
        const unsigned limit = side >= 1024 ? 512 : w != h ? 256 : 128;
        const unsigned levels = (e.packed >> 16) & 15;
        while (e.dropped + 1 < levels && (side >> e.dropped) > limit) ++e.dropped;
        e.topOnly = true;
    }
    // Borrow only the main block. This works for a contiguous file
    // and for a source with a separately allocated texture block.
    const auto head = pc::Pak::headSize(pak.file());
    PakView view;
    effects::ParticleLibrary particles;
    if (head && head <= pak.file().size() && view.LoadPcMain(pak.file().first(head), pak.textures().size()) &&
        LoadParticleLibrary(view, &particles, nullptr))
        planParticleMips(pak, particles, plan);
    return writePcTextures(pak, plan, textures, progress);
}
}
