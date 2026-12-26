#pragma once
// QoL, no counterpart in the original: what the running lesson waits for the player to do, read from its waiting script
// actions and their conditions (PlayerGoal, expression.h). The touch screen's hints (ui/touch_hints.h) and the scripted
// pupil (game/dev_pupil.h) go by it.
#include <optional>
#include <string>
#include <vector>

#include "script/expression.h"

namespace fsw::script {

struct PlayerTask {
    std::string action;  // the script action that waits
    std::vector<PlayerGoal> goals;
};
// What is still missing for the condition
void MissingGoals(const CExpression* e, std::vector<PlayerGoal>* goals);
// The lesson's tasks, what it asks for now before what it only waits for all the time
std::vector<PlayerTask> LessonTasks();
// What the lesson measures the camera by, each as a place far or near: a direction or a man to be looked at, and one that has been found and is to be looked at
// until the step is over
std::vector<scene::Vec3> LessonLooks();
// Where the lesson wants the fire sector, found or not: a place in the level, or something far away in a direction
std::optional<scene::Vec3> LessonSector();
// The fire order that it is working towards is suppression, from the moment that the sector is to be opened
bool LessonSuppresses();
// ... and the movement cursor, also while that stands there
std::vector<PlayerGoal> LessonPlaces();
// The lesson has a waypoint to order the team to, and the cursor stands on it
struct GuidedMove {
    bool guided = false, placed = false;
};
GuidedMove LessonMove();
// The enemies and the raised training targets that a waiting action wants down
std::vector<scene::Vec3> LessonTargets();
// ... the one nearest to `from`
std::optional<scene::Vec3> LessonTarget(const scene::Vec3& from);

}  // namespace fsw::script
