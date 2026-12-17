#pragma once

#include <iosfwd>
#include <set>

#include "ui/profile.h"
#include "script/expression.h"

namespace fsw::script {
class CScript;
bool ReadCheckpointInventory(std::istream& in, int (&items)[8]);
// Optional tail of an Oscar snapshot, after the last actor.
bool ReadCompletedScenes(std::istream& in, std::set<uint32_t>& scenes);
std::string CaptureCheckpoint(Checkpoint point, uint32_t responder = 0);
bool SaveCheckpoint(Checkpoint point, const std::string& label = {});
bool ResumeCheckpoint(Checkpoint point);
// dev only (the level cycler's save / load probe): restore a Kilo / Oscar snapshot into the running level
bool DevRestoreCheckpoint(Checkpoint point, const std::string& snapshot);

// Save points (CSavePointManager, CMissionScript::RegisterSavePoint 0x2e4fe0 / OnSavePoint 0x2e4600 /
// OnExitSavePoint 0x2e4e08 / OnRequestedSave 0x2e4eb8 / OnLoadedSavePoint 0x2e4f60): `owner` keeps the box's two
// script actions; the save is `point` (a report: under `label`), then the level reloads from it.
void RegisterSavePoint(CScript* owner, uint32_t box, Checkpoint point, const std::string& label = {});
void DisableSavePoint(uint32_t box);
void ResetSavePoints();
bool SavePointInRange(uint32_t box);
// CSavePointManager::DisableSavePoints 0x2e9568: no save point for the rest of the mission (a replay jumped into on a
// profile that has not unlocked the chapter at the replay's difficulty, MissionHandler::ProcessCommon 0x1732c8)
void DisableSavePoints();
// CLoadSaveManager::IsReadyToSave 0x1ac520: 5 ready; 0 busy (a cinematic, an action other than a move or fire),
// 1 / 2 Alpha / Bravo has a threat, 4 someone is moving or talking
int IsReadyToSave();
}  // namespace fsw::script
