#pragma once
// A game with the handhelds near by, without an access point: the menus and rules of a LAN game over the console's ad hoc
// network (fsw::adhoc). The system asks the player for it on a page of its own, which stands over the game's pictures.

namespace fswth::ad_hoc {

enum class State { OFF, CONNECTING, ON, FAILED };

// The Vita; on a computer only for the tests, with FSW_DEV_ADHOC
bool IsAvailable();
void Connect();
State GetState();
void Disconnect();

}  // namespace fswth::ad_hoc
