#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CLiveDownloadableContentHelper {
public:
    enum STATUS : int {
        UNKNOWN, CHECKING, AVAILABLE, NONE_AVAILABLE,
    };

    CLiveDownloadableContentHelper::STATUS GetContentStatus() const;
    CLiveDownloadableContentHelper();
    void Reset();
    void Check();
    void Update();

    CLiveDownloadableContentHelper::STATUS _contentStatus;
    XONLINETASK_HANDLE__ *_hTask;
};

}  // namespace fswth
