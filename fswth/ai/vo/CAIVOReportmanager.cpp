#include "fswth/ai/vo/CAIVOReportmanager.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/tokens.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static const float ON_TIME = 0.1f, OFF_TIME = 0.2f, DURATION = 30.0f;  // the light on the radio

const unsigned int CAIVOReportManager::Report::MAX_HINTS = 25;

CAIVOReportManager &CAIVOReportManager::Get() {
    static CAIVOReportManager singleton;
    return singleton;
}

void CAIVOReportManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteCRC(_pActiveReport ? _pActiveReport->_name : CRC());
        pStream->WriteCRC(_pSingleReport ? _pSingleReport->_name : CRC());
        pStream->WriteF32(CHUDCmd::Get()._RadioFlash[0]._DurationCDTimer);
    } else if (pass == LSP_LOAD) {
        const CRC active = pStream->ReadCRC(), single = pStream->ReadCRC();
        if (active.NotEmpty())
            SetReport(active, false);
        if (single.NotEmpty())
            SetReport(single, false);
        const float duration = pStream->ReadF32();
        local_players::ForEach([&] { CHUDCmd::Get().SetReportDuration(duration); });
    }
}

// VOReports.csv: "REPORT", "HINT" or "REMINDER" with a name starts a report, the names below it are its hints. The
// report "default" comes first.
bool CAIVOReportManager::Setup() {
    _bPlayingReport = false;
    ZeroFile file;
    file.OpenFile("VOReports.csv", "rt");
    if (!file)
        return false;
    Report report;
    auto add = [&] {
        if (report._numHints == 0)
            return;
        if (report == CRC("default"))
            _reports.Prepend(report);
        else
            _reports.Append(report);
    };
    char line[0x400];
    while (!file.Eof() && file.Gets(line, sizeof line)) {
        if (!line[0])
            continue;
        Tokens tokens(line);
        const char *pName = tokens.Next(",");
        if (!pName)
            return false;
        TAIVOReportType type = AI_VO_REPTYPE_NONE;
        if (!str::CompareNoCase(pName, "REPORT"))
            type = AI_VO_REPTYPE_REPORT;
        else if (!str::CompareNoCase(pName, "HINT"))
            type = AI_VO_REPTYPE_HINT;
        else if (!str::CompareNoCase(pName, "REMINDER"))
            type = AI_VO_REPTYPE_REMINDER;
        if (type == AI_VO_REPTYPE_NONE) {
            report.AddHint(pName);
            continue;
        }
        pName = tokens.Next(",");
        if (!pName)
            return false;
        add();
        report.Clear();
        report.SetName(pName);
        report.SetReportType(type);
    }
    add();
    Reset();
    return true;
}

void CAIVOReportManager::SetReport(CRC name, bool bIncoming) {
    for (auto it = _reports.GetHead(); it; it++) {
        Report &report = *it;
        if (!(report == name))
            continue;
        if (report._type == AI_VO_REPTYPE_REPORT)
            _pSingleReport = &report;
        else
            _pActiveReport = &report;
        if (bIncoming && (report._type == AI_VO_REPTYPE_REPORT || report._type == AI_VO_REPTYPE_HINT))
            local_players::ForEach([&] {
                for (CHUDRadioFlash &flash : CHUDCmd::Get()._RadioFlash)
                    flash.Activate(ON_TIME, OFF_TIME, DURATION);
            });
        return;
    }
    Reset();
}

void CAIVOReportManager::SetReport(const char *pReportName, bool bIncoming) {
    SetReport(CRC(pReportName), bIncoming);
}

// The name of the report on a team: in good shape with four soldiers, hurt with three of whom at most one is wounded
CRC CAIVOReportManager::GetTeamStatus(CAITeam *pTeam) {
    ZeroList<CCore *> soldiers;
    pTeam->GetRoot()->GetSoldiersDeep(soldiers, false);
    int wounded = 0;
    for (auto it = soldiers.GetHead(); it; it++) {
        CAISoldier *const pSoldier = (*it)->GetAISoldier();
        if (pSoldier && pSoldier->_pSoldier->_DmgState != 0)
            wounded++;
    }
    if (soldiers.GetCount() > 3)
        return CRC(0x457ae2a3);
    if (soldiers.GetCount() == 3 && wounded < 2)
        return CRC(0x582d55c8);
    return CRC(0x5f59d941);
}

void CAIVOReportManager::AbortReport(CAITeam *pTeam) {
    _bPlayingReport = false;
    local_players::ForEach([&] {
        for (CHUDRadioFlash &flash : CHUDCmd::Get()._RadioFlash)
            flash.Deactivate();
    });
}

// The original says nothing here: the report is only marked as given.
bool CAIVOReportManager::PlayReport(CAITeam *pTeam) {
    if (!pTeam)
        pTeam = CAIManager::Get().GetTeamByCRC(CFactionManager::Get().GetFaction(pTeam)->_alphaGroup, false);
    if (pTeam->_pLeaderAI && pTeam->_pLeaderAI->GetAISoldier()) {
        const bool bStatus = !_pActiveReport;
        if (bStatus) {
            SetReport(GetTeamStatus(pTeam), false);
            if (!_pActiveReport)
                return true;
        }
        _bPlayingReport = true;
        if (bStatus)
            Reset();
        _pSingleReport = nullptr;
    }
    return true;
}

void CAIVOReportManager::Reset() {
    _pSingleReport = nullptr;
    _pActiveReport = nullptr;
    local_players::ForEach([&] {
        for (CHUDRadioFlash &flash : CHUDCmd::Get()._RadioFlash)
            flash.Deactivate();
    });
}

CAIVOReportManager::CAIVOReportManager() : _pActiveReport(nullptr), _pSingleReport(nullptr), _bPlayingReport(false) {}

CAIVOReportManager::~CAIVOReportManager() {}

void CAIVOReportManager::Cleanup() {}

void CAIVOReportManager::Update(float dt) {}

void CAIVOReportManager::Report::Clear() {
    *this = Report();  // inlined
}

bool CAIVOReportManager::Report::operator==(CRC name) {
    return _name == name;  // inlined
}

void CAIVOReportManager::Report::operator++() {
    if (++_current >= _numHints)  // inlined
        _current = 0;
}

const CAIVOReportManager::Hint &CAIVOReportManager::Report::operator*() const {
    return _hints[_current];  // inlined
}

const CAIVOReportManager::Hint &CAIVOReportManager::Report::operator[](unsigned int index) {
    return _hints[index];  // inlined
}

unsigned int CAIVOReportManager::Report::GetCount() {
    return _numHints;  // inlined
}

CRC CAIVOReportManager::Report::GetName() {
    return _name;  // inlined
}

void CAIVOReportManager::Report::SetName(const char *pName) {
    _name = CRC(pName);  // inlined
}

void CAIVOReportManager::Report::SetReportType(TAIVOReportType type) {
    _type = type;  // inlined
}

TAIVOReportType CAIVOReportManager::Report::GetReportType() const {
    return _type;  // inlined
}

void CAIVOReportManager::Report::AddHint(const char *pName) {
    if (_numHints < MAX_HINTS)  // inlined
        _hints[_numHints++]._hintName = CRC(pName);
}

CAIVOReportManager::Report::Report(const CAIVOReportManager::Report &__that) {
    *this = __that;
}

CAIVOReportManager::Report::Report() : _numHints(0), _current(0), _type(AI_VO_REPTYPE_NONE) {}  // inlined

}  // namespace fswth
