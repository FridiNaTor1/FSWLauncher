#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace fsw::game {
class CAITeam;

// CAIVOReportManager 0x2430d0. A report takes priority once over the
// persistent reminder. The radio flash clock belongs to the HUD.
class CAIVOReportManager {
public:
    static CAIVOReportManager* Get();
    void Setup();
    void Load(std::string_view csv);
    void Select(uint32_t report, uint32_t reminder, bool notify = true);
    bool PlayReport(CAITeam* team);
    void AbortReport();
    void Update();
    uint32_t Pending() const { return pending; }
    uint32_t Reminder() const { return reminder; }
    size_t Count() const { return entries.size(); }

private:
    enum class Kind { Report, Hint, Reminder };
    struct Entry {
        Kind kind;
        uint32_t id;
        std::vector<uint32_t> clips;
        size_t next = 0;
    };
    std::vector<Entry> entries;
    uint32_t pending = 0, reminder = 0, playing = 0;
    Entry* Find(uint32_t id);
    void Reset();
    void SetReport(uint32_t id, bool notify);
};
}  // namespace fsw::game
