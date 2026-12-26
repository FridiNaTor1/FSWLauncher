#pragma once
#include "fswth/fwd.h"

namespace fswth {

enum XONLINE_FEEDBACK_TYPE : int {
    XONLINE_FEEDBACK_NEG_NICKNAME, XONLINE_FEEDBACK_NEG_GAMEPLAY, XONLINE_FEEDBACK_NEG_SCREAMING,
    XONLINE_FEEDBACK_NEG_HARASSMENT, XONLINE_FEEDBACK_NEG_LEWDNESS, XONLINE_FEEDBACK_POS_ATTITUDE,
    XONLINE_FEEDBACK_POS_SESSION, XONLINE_FEEDBACK_NEG_MESSAGE_INAPPROPRIATE = 10,
};

class CLiveFeedback {
public:
    CLiveFeedback();
    ~CLiveFeedback();
    void Update();
    bool IsBusy() const;
    bool SendFeedback(unsigned int gamepadIndex, const _XUID &player, XONLINE_FEEDBACK_TYPE feedback);

    XONLINETASK_HANDLE__ *_hFeedbackTask;
};

}  // namespace fswth
