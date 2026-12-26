#pragma once
namespace fsw::game::clicks {
// What the player's hands make the rifle in them do, as he hears it at his own ear. Made here, of a few ringing pieces of metal each: nothing is recorded.
enum Click { Out, In, Home, Empty, clicks };
void play(Click click);
}
