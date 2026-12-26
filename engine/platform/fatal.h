#pragma once
// The program can't go on: the reason goes to stderr and into the log file, and with a window of the player's into a box
// on the screen as well. No way out of a program without a reason that can be read afterwards.

namespace fsw::fatal {
// Of a program with a window and somebody in front of it; not in a test or a run without one. "" when it ends as it
// should: what goes wrong from then on is for the log file. A box that nobody closes ends the program after two minutes.
void showBoxes(const char* title);
// Without windows: how the reason comes onto the screen. It returns when the player has closed it.
void setBox(void (*show)(const char* message));
void say(const char* message);  // the caller then ends the program
void beforeTheEnd(void (*work)());  // what `quit` still has to do, such as files that are being written
[[noreturn]] void quit(const char* message, int code = 1);
// Writes down what would otherwise end the program without a word: an exception nobody catches and, on Windows, a crash
// with its code and place in the program.
void watch();
}  // namespace fsw::fatal
