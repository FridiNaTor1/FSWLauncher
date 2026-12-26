
#include <mutex>

#include "fswth/runtime/unported_list.h"
#include "platform/log.h"

namespace fswth {

namespace {
// Reports come from static initialisers too: nothing here may need construction before its first use.
struct Reports {
    std::mutex lock;
    std::vector<const char *> names;
    bool quiet = true;  // the ones before main() are only listed
};

Reports &GetReports() {
    static Reports *s_pReports = new Reports;
    return *s_pReports;
}
}  // namespace

bool ReportUnported(const char *pName) {
    Reports &reports = GetReports();
    std::lock_guard<std::mutex> guard(reports.lock);
    reports.names.push_back(pName);
    if (!reports.quiet)
        fsw::log::print("unported: %s", pName);
    return true;
}

std::vector<const char *> GetUnportedCalls() {
    Reports &reports = GetReports();
    std::lock_guard<std::mutex> guard(reports.lock);
    return reports.names;
}

void SetUnportedQuiet(bool quiet) {
    Reports &reports = GetReports();
    std::lock_guard<std::mutex> guard(reports.lock);
    reports.quiet = quiet;
}

}  // namespace fswth
