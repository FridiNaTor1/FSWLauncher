#include "fswth/network/game_content.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "engine/platform/log.h"
#include "fswth/import/content_number.h"
#include "fswth/import/triangle_tree.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/prepared/level.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/files.h"
#include "fswth/utility/OS.h"

namespace fswth::game_content {

namespace {
void Add(std::vector<uint8_t> &to, uint32_t value) {
    for (int i = 0; i < 4; i++)
        to.push_back(static_cast<uint8_t>(value >> 8 * i));
}

// What the campaign says of the mission: sides, squads, objectives, the triggers of its settings
uint32_t Campaign(const CCampaign &campaign, const CamLevel &level) {
    std::vector<uint8_t> data;
    Add(data, static_cast<uint32_t>(level.flags));
    Add(data, static_cast<uint32_t>(level.spFaction.crc));
    for (const CRC &objective : level.objectives)
        Add(data, static_cast<uint32_t>(objective.crc));
    for (int i = 0; i < level.count; i++) {
        const CamFaction &faction = level.factions[i];
        Add(data, static_cast<uint32_t>(faction.name.crc));
        Add(data, static_cast<uint32_t>(faction.count));
        for (int slot = 0; slot < faction.count; slot++) {
            Add(data, static_cast<uint32_t>(faction.slots[slot].name.crc));
            data.push_back(faction.slots[slot].optional);
        }
    }
    const CamChapter &chapter = campaign.GetChapterFromLevel(level.displayName);
    for (int i = 0; i < chapter.paramCount; i++) {
        Add(data, static_cast<uint32_t>(chapter.params[i].count));
        for (const CRC &trigger : chapter.params[i].triggers)
            Add(data, static_cast<uint32_t>(trigger.crc));
    }
    for (const auto &replacements : chapter.replacements)
        for (const CRC &replacement : replacements)
            Add(data, static_cast<uint32_t>(replacement.crc));
    return CalcCRC(data.data(), data.size());
}

uint32_t Compute(CRC name) {
    CCampaignManager &campaigns = CCampaignManager::Get();
    if (!campaigns.CampaignExistsFromLevel(name))
        return 0;
    const CCampaign &campaign = campaigns.GetCampaign(campaigns.GetCampaignFromLevel(name));
    const CamLevel &level = campaign.GetLevel(name);
    std::string file = level.file, error;
    file.resize(std::min(file.find('.'), file.size()));
    const std::string folder = campaign._DLPath ? std::string(campaign._DLPath) + "\\" : std::string();
    const std::string pakPath = (folder.empty() ? std::string(g_DataPath) + "Chapters\\" : folder) + file + ".pak";
    const std::string cinPath = (folder.empty() ? std::string(g_DataPath) + "Cinematics\\" : folder) + file + ".CIN";
    import::ContentNumber number;
    number.parts.push_back({"campaign", Campaign(campaign, level)});
    // 0 also stands for a machine without the deliberate corrections (FSWTH_AS_ORIGINAL): the same mission can go another way there
    number.parts.push_back({"trees", AsOriginal() ? 0 : import::TriangleTree::kBuilder});
    std::vector<unsigned char> data;
    import::WldPak pak;
    if (!files::Exists(pakPath.c_str())) {
        // A set of prepared levels alone has the numbers of the pak and its scenes
        std::ifstream in(files::DataFolder() / prepared::fileName(pakPath), std::ios::binary);
        if (!in || !prepared::readContent(in, nullptr, number)) {
            std::fprintf(stderr, "%s: no content\n", pakPath.c_str());
            return 0;
        }
        const uint32_t total = number.total();
        return total ? total : 1;
    }
    if (!files::Read(pakPath.c_str(), data) || !pak.load(data, &error) || !import::AddLevelContent(pak, file, number, &error)) {
        std::fprintf(stderr, "%s: %s\n", pakPath.c_str(), error.c_str());
        return 0;
    }
    // Without a file there are no scenes.
    for (const std::string &path : {cinPath, std::string(g_DataPath) + "Cinematics\\common.CIN"}) {
        import::CinematicFile scenes;
        if (files::Read(path.c_str(), data) && (!scenes.read(data, &error) || !import::AddCinematicContent(scenes, number, &error)))
            std::fprintf(stderr, "%s: %s\n", path.c_str(), error.c_str());
    }
    const uint32_t total = number.total();
    std::string line;
    char text[16];
    for (const auto &part : number.parts) {
        std::snprintf(text, sizeof text, " %08x", part.number);
        line += " " + part.what + text;
    }
    fsw::log::print("Content of %s: %08x, of%s", file.c_str(), total, line.c_str());
    return total ? total : 1;
}
}  // namespace

uint32_t Of(CRC level) {
    static std::map<int, uint32_t> s_Known;
    const auto [it, bNew] = s_Known.try_emplace(level.crc, 0);
    if (bNew)
        it->second = Compute(level);
    return it->second;
}

}  // namespace fswth::game_content
