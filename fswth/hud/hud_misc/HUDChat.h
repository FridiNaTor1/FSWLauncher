#pragma once
#include "fswth/fwd.h"

namespace fswth {

class HUDChat {
public:
    HUDChat(const HUDChat &) = default;
    HUDChat();
    ~HUDChat() = default;
    void Setup();
    void Cleanup();
    void Update(float);
    void Submit(ZeroCamera *);
    void SetVisible(bool);
    bool GetVisible() const;
    void AddMessage(const char *, ZeroColor);
    void AddIncomingMessage(const char *);
    void ActivateEdit(bool);
    bool IsEditActive();
    static void HandleKeyEvent(InputKeyEvent &);
    HUDChat &operator=(const HUDChat &) = default;
};

extern HUDChat g_HUDChat;

}  // namespace fswth
