// UPGRADE WITH... for Ten Hammers (upgrade.h): what each platform's copy holds, and the plan.
#include <algorithm>

#include "th_manifest.h"
#include "upgrade.h"

namespace fsw::install {
namespace {
// Measured over the 20 levels and the menus (23 December 2026): the PS2 USA, Xbox USA and Steam copies through
// fswth/import; the other releases of a platform have the same pictures and meshes. Order: Ps2, Xbox, Pc.
constexpr uint32_t kBigger[3][3] = {{0, 5433, 5611}, {129, 0, 2800}, {0, 0, 0}};  // [from][to]: surfaces bigger in `to`
constexpr uint32_t kTriangles[3] = {5242901, 7275677, 7275645};
constexpr uint32_t kLevelTotal = 20;
constexpr uint32_t kRate[3] = {12000, 22050, 22050};  // most sounds
constexpr uint32_t kDamagedCalls = 54;  // in GOG's copy of kThSpeechCommon

int fam(const Release& r) { return static_cast<int>(r.family); }

// The languages of the texts, as far as the port's menus have them. The PC has Japanese, Polish, Russian and Czech too and
// the PS2 disc of Japan Japanese; the port has no menu texts of its own in those.
std::vector<std::string> languages(const Release& r) {
    const std::string_view id = r.id;
    if (r.family == Family::Ps2 && id != "th-ps2-europe" && id != "th-ps2-germany") return {"English"};
    return {"English", "French", "German", "Italian"};
}

std::vector<std::string> films(const Release& r, bool attract) {
    std::vector<std::string> out;
    for (const ManifestFile& f : r.manifest().files) {
        const std::string_view path = f.path;
        const bool isAttract = path.starts_with("video/attract") || path.starts_with("VIDEO/ATTRACT");
        if (attract ? isAttract : isAttract || path.starts_with("video/") || path.starts_with("BOLT/MMIVID") || path.starts_with("VIDEO/"))
            out.emplace_back(path);
    }
    return out;
}
// Ten films of the story and the soldiers, 19 drills: every platform has them, the PS2 in one archive.
constexpr uint32_t kFilms = 29;
bool intactCalls(const Release& r) { return r.family != Family::Ps2 && std::string_view(r.id) != "th-pc-gog"; }
}  // namespace

UpgradePlan planUpgradeTh(const InstallState& state, const Release& source) {
    UpgradePlan plan;
    plan.source = &source;
    const Release& old = *state.primary;
    const auto before = languages(old), theirs = languages(source);
    plan.switchPrimary = &source != &old && (fam(source) > fam(old) || (fam(source) == fam(old) && theirs.size() > before.size()));
    const Release& now = plan.switchPrimary ? source : old;

    // What stays or comes in file by file: films only another platform has, and the calls GOG's copy has damaged
    const auto add = [&](const std::string& path, const Release* from) {
        if (from->family == now.family && path != kThSpeechCommon) return;
        if (path == kThSpeechCommon && (now.family == Family::Ps2 || intactCalls(now))) return;
        // the PS2 discs' own films are one film in several languages
        for (const ExtraFile& f : plan.extras)
            if (f.path == path || (path != kThSpeechCommon && f.path != kThSpeechCommon && f.from != from && f.from->family == from->family)) return;
        plan.extras.push_back({path, from});
    };
    for (const ExtraFile& f : state.extras) add(f.path, f.from);
    const auto addOf = [&](const Release& r) {
        for (const auto& path : films(r, true)) add(path, &r);
        if (intactCalls(r)) add(std::string(kThSpeechCommon), &r);
    };
    if (plan.switchPrimary) addOf(old);
    const size_t staying = plan.extras.size();
    addOf(source);

    const auto gain = [&](Gain::Kind kind, uint32_t count, uint32_t from = 0, uint32_t to = 0) {
        plan.gains.push_back({kind, count, {}, from, to, &source});
    };
    if (plan.switchPrimary) {
        const int a = fam(old), b = fam(source);
        if (kBigger[a][b]) gain(Gain::Kind::Textures, kBigger[a][b]);
        if (kTriangles[b] > kTriangles[a] + kTriangles[a] / 100) gain(Gain::Kind::Models, kLevelTotal, kTriangles[a], kTriangles[b]);
        if (kRate[b] > kRate[a]) gain(Gain::Kind::Audio, 0, kRate[a], kRate[b]);
        Gain more{Gain::Kind::Languages, 0, {}, 0, 0, &source};
        for (const auto& l : theirs)
            if (std::ranges::find(before, l) == before.end()) more.names.push_back(l);
        more.count = uint32_t(more.names.size());
        if (more.count) plan.gains.push_back(more);
    }
    uint32_t newFilms = plan.switchPrimary && source.family != old.family
                            ? kFilms + uint32_t(source.family == Family::Ps2 ? 0 : films(source, true).size())
                            : 0;
    bool calls = plan.switchPrimary && old.family != Family::Ps2 && !intactCalls(old) && intactCalls(source);
    uint32_t attract = 0;
    for (size_t i = staying; i < plan.extras.size(); ++i) {
        if (plan.extras[i].path == kThSpeechCommon) calls = true;
        else ++attract;
    }
    newFilms += source.family == Family::Ps2 ? std::min(attract, 1u) : attract;
    if (newFilms) gain(Gain::Kind::Movies, newFilms);
    if (calls) gain(Gain::Kind::IntactSounds, kDamagedCalls);
    if (plan.gains.empty()) {
        plan.switchPrimary = false;
        plan.extras = state.extras;
        plan.blocked = "Nothing to gain: you already have everything from this version.";
        return plan;
    }
    // what stays: shown after the gains
    if (plan.switchPrimary)
        for (const Family family : {Family::Xbox, Family::Ps2}) {
            Gain stays{Gain::Kind::KeptFiles, 0, {}, 0, 0, nullptr};
            for (size_t i = 0; i < staying; ++i)
                if (plan.extras[i].from->family == family && plan.extras[i].path != kThSpeechCommon) ++stays.count, stays.source = plan.extras[i].from;
            if (stays.count && family == Family::Ps2) stays.count = 1;
            if (stays.count) plan.gains.push_back(stays);
        }
    return plan;
}
}  // namespace fsw::install
