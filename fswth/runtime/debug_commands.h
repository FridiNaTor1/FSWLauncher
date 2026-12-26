#pragma once
// What the debug menu, its console and the file of --debug-commands can do: one line of text each. "help" lists them.
// Looking changes nothing. What changes the game is for single player only and marks the mission: its medals, scores
// and replays are not kept (CScoreManager::_bDebugUsed).
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "fswth/fwd.h"

namespace fswth::debug_commands {

// What the line has to say, without a line end; several lines are possible
std::string Run(const std::string &line);

// One of the original menu's commands (CNavigationMenu) on one man or vehicle
void ExecuteOnCore(CCore *pCore, const char *pCommand);

// False online and while a replay runs
bool MayChange();
void MarkUsed();
bool WasUsed();

// The original's own switches for its developers
struct Switch {
    const char *name;
    bool *value;
    bool changesGame;  // else it only draws or writes
    const char *what;
    bool normal;       // as the game starts
};
std::vector<Switch> &Switches();
void SetSwitch(Switch &s, bool bOn);

// The file of --debug-commands, FRAME[-LAST[/EVERY]] COMMAND on a line, and at the start of a step what is due of it:
// `run` gets the command and gives what it says
bool ReadFile(const std::filesystem::path &path);
void RunFile(std::string (*run)(const std::string &line));

// At the start of every step: a mission that begins with a switch set is marked as well, and online they are all put back
void CheckSwitches();

using Rows = std::vector<std::pair<std::string, std::string>>;
Rows CoreData(CCore *pCore);
// The parts of a trigger with their state: + set, - not set
std::string DescribeTrigger(CExpression *pTrigger);

}  // namespace fswth::debug_commands
