#pragma once
// CUILiveManager's trade screens (0x1de798..0x1df730) and the online
// options menu (MyLiveMenu) of a network game.
#include <string>

namespace ui::live {
// TradeSavedReplay 0x1deb00: DispatchReplayMenu's Send Replay button
// offers the replay that was just saved.
void TradeSavedReplay(std::string savedName);
void Trade();              // Trade 0x1de950 (MyLiveMenu's TRADE)
void CancelTrade();        // CancelTrade 0x1df268 (CANCEL_TRADE)
void UpdateTradeButton();  // UpdateTradeButton (UPDATE_TRADE_BUTTON)
// The pause menu's Online Options entry (menu.InGame.PauseMenu.MyLive).
void LoadMyLive();
void AddMyLiveButton();
// CUILiveManager::Update 0x1df780: TradeUpdate each menu frame.
void Update();

// CUIRecentPlayersManager 0x1e8a78..: up to 11 partners, newest first,
// kept for this run of the game (GameState Persist / Restore).
void AddRecentPlayer(const std::u16string& name);
void RecentPlayersList();  // GetRecentPlayersList 0x1e9320 (RECENTPLAYERS_LIST)

// CHUDLiveMessageIndicator +0x10c advances in HUD and menu updates.
// Render may be skipped or repeated for the same simulation step.
struct TradeBlink {
    void Update(float dt, bool offered) { elapsed = offered ? elapsed + dt : 0; }
    bool Visible() const;
private:
    float elapsed = 0;
};
void ResetIndicator();
void UpdateIndicator(float dt);

// CHUDLiveMessageIndicator::Render 0x201f20 into the current UI draw list:
// the partner's voice icon and the blinking trade offer.
void RenderIndicator();
}
