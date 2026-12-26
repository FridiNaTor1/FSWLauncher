// Mistakes in the levels' scripts, mended the same way whatever release a level comes from. Some releases have some of
// it already.
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <string>

#include "import/canonical.h"
#include "import/wld.h"
#include "import/world.h"
#include "interface/crc.h"

namespace fswth::import {
namespace {
// A script says this about this
struct Value { std::string_view level, script, what, value; };
constexpr Value kValues[] = {
    // The dog behind the window: two sentences that no release after the first one plays
    {"ac_artscenter", "SCR_CIN_dogreact", "active", "1"},
    {"ac_artscenter", "SCR_CIN_nodog", "active", "1"},
    // The mark over the wounded officer goes when he is where he should be: the script named one that is not there
    {"bd_startbusdepot", "SCR_OBJMARKER_C-DeliverLeader_DEACCASEVACE", "GenericString", "SCR_OBJMARKER_C-DeliverLeader_ACTIVATECASEVAC"},
    // The ribbon is for foresight
    {"bd_startbusdepot", "SCR_RIBBON_foresight", "RibbonDesc", "BD_S.script.ribbons.foresight"},
    // What the blast leaves on the road
    {"bd_startbusdepot", "SCR_SHOWPROP_Decal1", "Prop", "RoadDecal1"},
    {"bd_startbusdepot", "SCR_SHOWPROP_Decal2", "Prop", "RoadDecal2"},
    {"bd_startbusdepot", "SCR_SHOWPROP_Decal3", "Prop", "RoadDecal3"},
    {"bd_startbusdepot", "SCR_HIDEPROP_Decal1", "Prop", "RoadDecal1"},
    {"bd_startbusdepot", "SCR_HIDEPROP_Decal2", "Prop", "RoadDecal2"},
    {"bd_startbusdepot", "SCR_HIDEPROP_Decal3", "Prop", "RoadDecal3"},
    // Both cars have to be full, not only the first
    {"ac_mpartscenter", "SCR_LoadLeadHumvee", "FinishedTrigger", "MT_MountedUpFront"},
    {"ac_mpartscenter", "SCR_LoadRearHumvee", "FinishedTrigger", "MT_MountedUpRear"},
};
// A manual trigger that another one, or two, set for good: once it is on, it stays on. The new ones are made here.
struct Relay { std::string_view level, script, trigger, first, second; };
constexpr Relay kRelays[] = {
    {"ac_mpartscenter", "SCR_SetMountedUp", "MT_MountedUp", "MT_MountedUpFront", "MT_MountedUpRear"},
    // A side that has won or is gone stays so
    {"pa_mpparliament", "StickyWin_AR", "MT_winALRA", "MT_winALRAFILTER", {}},
    {"pa_mpparliament", "StickyElim_AR", "MT_Elim_alra", "MT_Elim_alraFILTER", {}},
    {"pa_mpparliament", "StickyWin_US", "MT_winUS", "MT_winUSFILTER", {}},
    {"pa_mpparliament", "StickyElim_US", "MT_Elim_us", "MT_Elim_usFILTER", {}},
    {"pa_mpparliament", "StickyWin_Mil", "MT_winMIL", "MT_winMILFILTER", {}},
    {"pa_mpparliament", "StickyElim_Mil", "MT_Elim_mil", "MT_Elim_milFILTER", {}},
    {"pa_mpparliament", "StickyWin_Muj", "MT_winMUJ", "MT_winMUJFILTER", {}},
    {"pa_mpparliament", "StickyElim_Muj", "MT_Elim_muj", "MT_Elim_mujFILTER", {}},
};
// The new triggers, in the order they are made (a level counts its triggers)
struct Trigger { std::string_view level, name; };
constexpr Trigger kTriggers[] = {
    {"ac_mpartscenter", "MT_MountedUpRear"}, {"ac_mpartscenter", "MT_MountedUpFront"},
    {"pa_mpparliament", "MT_Elim_usFILTER"}, {"pa_mpparliament", "MT_Elim_mujFILTER"},
    {"pa_mpparliament", "MT_Elim_alraFILTER"}, {"pa_mpparliament", "MT_Elim_milFILTER"},
    {"pa_mpparliament", "MT_winUSFILTER"}, {"pa_mpparliament", "MT_winMUJFILTER"},
    {"pa_mpparliament", "MT_winALRAFILTER"}, {"pa_mpparliament", "MT_winMILFILTER"},
};

uint32_t Name(std::string_view s) { return CalcLowerCRC(static_cast<const void*>(s.data()), s.size()); }
std::string_view Text(const WorldPart& c) { return {reinterpret_cast<const char*>(c.data.data()), c.data.size()}; }
// The place and length of what a script says about something, without quotation marks; npos when it says nothing
std::pair<size_t, size_t> Find(std::string_view text, std::string_view what) {
    std::string line = std::string(1, '\0') + std::string(what) + " = ";
    const size_t at = text.find(line);
    if (at == text.npos) return {text.npos, 0};
    size_t from = at + line.size(), to = std::min(text.find('\0', from), text.size());
    if (to - from >= 2 && text[from] == '"' && text[to - 1] == '"') ++from, --to;
    return {from, to - from};
}
std::string_view Get(std::string_view text, std::string_view what) {
    const auto [at, size] = Find(text, what);
    return at == text.npos ? std::string_view() : text.substr(at, size);
}
}  // namespace

void MendLevel(WldPak& pak, std::string_view level) {
    const auto here = [&](const auto& rule) { return rule.level == level; };
    if (std::ranges::none_of(kValues, here) && std::ranges::none_of(kRelays, here)) return;
    const auto* file = pak.findFile(level);
    World world;
    if (!file || !world.read(file->data)) return;
    std::vector<WorldPart> chunks;
    for (const auto& c : world.chunks) chunks.push_back({c.tag, {c.data.begin(), c.data.end()}});
    const auto script = [&](std::string_view name) {
        return std::ranges::find_if(chunks, [&](const WorldPart& c) { return c.tag == WorldTag("BEHV") && Get(Text(c), "name") == name; });
    };
    const auto behindTheLast = [&](uint32_t tag, std::vector<uint8_t> data) {
        const auto last = std::ranges::find(chunks.rbegin(), chunks.rend(), tag, &WorldPart::tag);
        chunks.insert(last.base(), {tag, std::move(data)});
    };
    for (const Value& v : kValues) {
        if (!here(v)) continue;
        const auto c = script(v.script);
        if (c == chunks.end()) continue;
        const auto [at, size] = Find(Text(*c), v.what);
        if (at == std::string_view::npos || Text(*c).substr(at, size) == v.value) continue;
        c->data.erase(c->data.begin() + ptrdiff_t(at), c->data.begin() + ptrdiff_t(at + size));
        c->data.insert(c->data.begin() + ptrdiff_t(at), v.value.begin(), v.value.end());
    }
    for (const Trigger& t : kTriggers) {
        if (!here(t)) continue;
        // like any other trigger that only scripts set
        const WorldPart* like = nullptr;
        bool there = false;
        for (const WorldPart& c : chunks) {
            if (c.tag != WorldTag("TRIG") || c.data.size() < sizeof(WLDTrigger)) continue;
            WLDTrigger r;
            std::memcpy(&r, c.data.data(), sizeof r);
            there |= r.name == Name(t.name);
            if (r.type == Name("Manual") && !r.repeat && !r.cheat && r.easy && r.hard && !like) like = &c;
        }
        if (there || !like) continue;
        auto data = like->data;
        const uint32_t name = Name(t.name);
        std::memcpy(&data[offsetof(WLDTrigger, name)], &name, 4);
        behindTheLast(WorldTag("TRIG"), std::move(data));
    }
    for (const Relay& r : kRelays) {
        if (!here(r)) continue;
        if (script(r.script) == chunks.end()) {
            std::string text;
            const auto line = [&](const std::string& s) { text += s + '\0'; };
            const auto name = [](std::string_view s) { return std::string(s); };
            line("[CPermanentTriggerDescriptor]"), line("name = " + name(r.script)), line("active = 1");
            line("ManualTrigger = \"" + name(r.trigger) + '"');
            line("UseTriggerList = 1"), line("trigger = " + name(r.first) + " 0");
            if (!r.second.empty()) line("trigger = " + name(r.second) + " 2");  // and
            line("TimeDelay = 0.000000"), line("Update = 0"), line("Set = 1"), line("Easy = 1"), line("Hard = 1"), line("Cheat = 0"), line("Toggle = 0");
            line("/end");
            behindTheLast(WorldTag("BEHV"), {text.begin(), text.end()});
        }
        // The sides' own triggers go through the new ones
        for (WorldPart& c : chunks)
            if (c.tag == WorldTag("FACT") && c.data.size() >= sizeof(WLDFaction))
                for (const size_t at : {offsetof(WLDFaction, eliminatedTrigger), offsetof(WLDFaction, victoryTrigger)}) {
                    uint32_t trigger;
                    std::memcpy(&trigger, &c.data[at], 4);
                    if (trigger != Name(r.trigger)) continue;
                    trigger = Name(r.first);
                    std::memcpy(&c.data[at], &trigger, 4);
                }
    }
    pak.setFile(file->crc, WriteWorld(world.names, chunks));
}
}  // namespace fswth::import
