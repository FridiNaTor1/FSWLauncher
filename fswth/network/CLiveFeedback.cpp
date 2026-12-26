#include "fswth/network/CLiveFeedback.h"

// What the players thought of each other went to Xbox Live's staff. WarriorSpy collects nothing of the kind: the pages
// thank for it as they did, and nothing is sent.
namespace fswth {

CLiveFeedback::CLiveFeedback() {
    _hFeedbackTask = nullptr;
}

CLiveFeedback::~CLiveFeedback() = default;

void CLiveFeedback::Update() {
}

bool CLiveFeedback::IsBusy() const {
    return _hFeedbackTask != nullptr;
}

bool CLiveFeedback::SendFeedback(unsigned int, const _XUID &, XONLINE_FEEDBACK_TYPE) {
    return true;
}

}  // namespace fswth
