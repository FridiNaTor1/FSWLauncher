#include "game/report.h"

#include <algorithm>

#include "game/ai.h"
#include "game/ai_voice.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/objects.h"
#include "interface/crc.h"
#include "utility/zero_file.h"

namespace fsw::game {

CAIVOReportManager* CAIVOReportManager::Get() {
    static CAIVOReportManager manager;
    return &manager;
}

void CAIVOReportManager::Setup() {
    const ZeroFile file("VOReports.csv", "rt");
    Load(file.IsOpen() ? std::string_view(reinterpret_cast<const char*>(file.Data()), file.Size()) : std::string_view{});
}

// 0x243250. Each section header names a group, subsequent rows name
// cinematics. The level file may have several alternatives per group.
void CAIVOReportManager::Load(std::string_view csv) {
    entries.clear();
    playing = 0;
    Reset();
    for (const auto& row : ParseCsv(std::string(csv.substr(0, csv.find('\0'))))) {
        if (row.empty() || row[0].empty()) continue;
        const auto id = CalcStrCRC(row[0].c_str());
        if (id == CalcLowerCRC("REPORT") || id == CalcLowerCRC("HINT") || id == CalcLowerCRC("REMINDER")) {
            if (row.size() < 2 || row[1].empty()) continue;
            const auto kind = id == CalcLowerCRC("REPORT") ? Kind::Report :
                              id == CalcLowerCRC("HINT") ? Kind::Hint : Kind::Reminder;
            entries.push_back({kind, CalcStrCRC(row[1].c_str()), {}});
        } else if (!entries.empty()) entries.back().clips.push_back(id);
    }
    std::erase_if(entries, [](const auto& e) { return e.clips.empty(); });
}

CAIVOReportManager::Entry* CAIVOReportManager::Find(uint32_t id) {
    for (auto& e : entries) if (e.id == id) return &e;
    return nullptr;
}

void CAIVOReportManager::Reset() {
    pending = reminder = 0;
    coop::ForEachView([] { CHUDCmd::Get()->ReportReady(false); });
}

// CActivateReport::OnPlayReport 0x2d6dd0, SetReport 0x243740.
void CAIVOReportManager::Select(uint32_t report, uint32_t followup, bool notify) {
    Reset();
    if (report) SetReport(report, notify);
    if (followup) SetReport(followup, notify);
}

void CAIVOReportManager::SetReport(uint32_t id, bool notify) {
    const auto* entry = Find(id);
    if (!entry) return Reset();
    if (entry->kind == Kind::Report) pending = id;
    else reminder = id;
    if (!notify || entry->kind == Kind::Reminder) return;
    coop::ForEachView([] { CHUDCmd::Get()->ReportReady(true); });
    if (entry->kind == Kind::Report) {
        auto* alpha = CAIManager::Get()->GetTeamByCRC(kTeam0);
        if (alpha && alpha->leader)
            CCinematicManager::Get()->StartCinematic(alpha->leader, CalcStrCRC("I_ReportIn"), false, false, nullptr, 1, false, true);
    }
}

// 0x2438d8. The root team includes the buddy teams.
static uint32_t TeamStatus(const CAITeam& team) {
    const int count = team.GetSoldierCount(true);
    const auto injured = std::count_if(team.soldiers.begin(), team.soldiers.end(),
        [](const auto* s) { return s->human && s->human->bodyState != 0; });
    if (count < 3 || (count < 4 && injured > 1)) return 0x5f59d941;
    return count < 4 ? 0x582d55c8 : 0x457ae2a3;
}

// 0x243a98. The fallback is selected before testing the pending report.
bool CAIVOReportManager::PlayReport(CAITeam* team) {
    if (!team) team = CAIManager::Get()->GetTeamByCRC(kTeam0);
    if (!team || !team->leader) return true;
    const bool fallback = !reminder;
    if (fallback) SetReport(TeamStatus(*team), false);
    if (!reminder) return true;
    auto* leader = team->leader;
    auto* cinema = CCinematicManager::Get();
    auto* entry = Find(pending ? pending : reminder);
    if (cinema->IsDone() && entry) {
        leader->KillActions(true, nullptr, false);
        const auto clip = entry->clips[entry->next];
        if (leader->IsFinished() && cinema->StartCinematic(leader, clip, false, false, nullptr, 1,
                                                           true, false, true, {.interruptible = true})) {
            playing = clip;
            if (!pending) entry->next = (entry->next + 1) % entry->clips.size();
            if (fallback) Reset();
            pending = 0;
            return true;
        }
    }
    CAIVOManager::Get()->Send({0x4e070ee4, nullptr, leader, nullptr, {}});
    return false;
}

// 0x2436e8 watches the manager completion bit, including a queued successor.
void CAIVOReportManager::Update() {
    if (playing && CCinematicManager::Get()->IsDone()) {
        playing = 0;
        coop::ForEachView([] { CHUDCmd::Get()->ReportReady(false); });
    }
}

// 0x243a18 always clears the radio lights, even before playback.
void CAIVOReportManager::AbortReport() {
    auto* cinema = CCinematicManager::Get();
    if (!cinema->IsDone() && cinema->killOnStart) cinema->Kill();
    playing = 0;
    coop::ForEachView([] { CHUDCmd::Get()->ReportReady(false); });
}
}  // namespace fsw::game
