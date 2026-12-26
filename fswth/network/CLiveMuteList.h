#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

class CLiveMuteList {
public:
    CLiveMuteList();
    ~CLiveMuteList();
    bool IsInit() const;
    bool IsWorking() const;
    void Init(uint32_t userIndex);
    void Kill();
    bool SetMuted(const _XUID &player, bool isMuted);
    bool IsMuted(const _XUID &player) const;
    void Update();
    void OpenList();
    void UpdateList();
    void CloseList();
    int FindPlayer(const _XUID &player) const;

    XONLINETASK_HANDLE__ *_hStartupTask;
    XONLINETASK_HANDLE__ *_hListTask;
    _XONLINE_MUTELISTUSER _mutelist[250];
    uint32_t _userIndex;
    uint32_t _count;
};

}  // namespace fswth
