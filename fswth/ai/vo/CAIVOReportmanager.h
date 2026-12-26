#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

enum TAIVOReportType : int {
    AI_VO_REPTYPE_NONE, AI_VO_REPTYPE_REPORT, AI_VO_REPTYPE_HINT, AI_VO_REPTYPE_REMINDER,
};

class CAIVOReportManager {
public:
    struct Hint;
    class Report;
    struct Hint {
        CRC _hintName;
    };
    class Report {
    public:
        void Clear();
        bool operator==(CRC);
        void operator++();
        const CAIVOReportManager::Hint &operator*() const;
        const CAIVOReportManager::Hint &operator[](unsigned int);
        unsigned int GetCount();
        CRC GetName();
        void SetName(const char *);
        void SetReportType(TAIVOReportType);
        TAIVOReportType GetReportType() const;
        void AddHint(const char *);
        Report(const CAIVOReportManager::Report &__that);
        Report();
        Report &operator=(const Report &) = default;

        CRC _name;
        unsigned int _numHints;
        unsigned int _current;
        CAIVOReportManager::Hint _hints[25];
        TAIVOReportType _type;
        static const unsigned int MAX_HINTS;
    };

    static CAIVOReportManager &Get();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void SetReport(const char *pReportName, bool bIncoming);
    void SetReport(CRC, bool);
    bool PlayReport(CAITeam *pTeam);
    void AbortReport(CAITeam *pTeam);
    void Reset();
    CRC GetTeamStatus(CAITeam *pTeam);
    CAIVOReportManager(const CAIVOReportManager &) = default;
    CAIVOReportManager();
    ~CAIVOReportManager();
    CAIVOReportManager &operator=(const CAIVOReportManager &) = default;

    ZeroList<CAIVOReportManager::Report> _reports;
    CAIVOReportManager::Report *_pActiveReport;
    CAIVOReportManager::Report *_pSingleReport;
    bool _bPlayingReport;
    CRC _cPlayingReportCRC;
};

}  // namespace fswth
