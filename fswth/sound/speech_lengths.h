#pragma once
#include <filesystem>
#include <string>

#include "fswth/libraries/zero/ZeroCRC.h"

// Not in the original, where all consoles had the same disc: how long a spoken line takes decides when a man says the next
// one and when a scene goes on. Another language or another release has other lengths, so that in a session over a network
// all machines take the host's, for the lines he has. Everybody hears their own.
namespace fswth {

class CSoundController;

namespace speech_lengths {

// This machine's, of the banks that are loaded
std::string Own();
// The session's until Forget; false: that is no table
bool Use(const std::string &table);
void Forget();
// A replay has what its mission asked about the lines, and the answers count for its playback, on whatever copy; for a line
// it did not ask about this machine's do.
std::string Asked();
void UseKept(const std::string &table);
extern void (*g_AfterLoading)();  // for tests, which give several copies one table
// Every level from now on takes the table of this file; the first one that finds none writes its own there
void Share(const std::filesystem::path &file);

// The cue of a line: with the bank its table stands for
CRC GetCue(const char *pszLine, VO_TABLE table);
bool Exists(CRC cue);
// Of a line said in several ways a copy of the PS2's has not all. Whose lengths count has no length for those: then the
// next way it has is said, on all machines. `cue`: with the bank, without the number.
int Wording(CRC cue, CRC line, int variation);
// The list has the lines of all releases, a PS2's disc not all sounds: whether the copy that counts is one like that and
// has none for this line, which its own list lacks. The few that the Xbox's list has without a sound stay unsaid.
bool IsLacking(CRC cue, CRC line, int variation);
// In seconds; `pController`: the cue as this machine has it, nullptr: not at all. Negative: it can't be spoken.
float Of(CRC cue, const CSoundController *pController);
// How many pictures of a mouth a line has, by the line's own name; -1: none. A scene goes on when the mouth stands still.
int Mouth(CRC line);

}  // namespace speech_lengths
}  // namespace fswth
