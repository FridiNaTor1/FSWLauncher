#include "script/player_goals.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "game/ai.h"
#include "game/hud_widgets.h"
#include "game/objects.h"
#include "interface/crc.h"
#include "script/script_manager.h"
#include "script/training.h"
#include "script/triggers.h"

namespace fsw::script {
namespace {

// The actions that answer a mistake or only watch: nothing to work towards
bool Watches(const std::string& name) {
    for (const char* part : {"KillCinemas", "Remind", "Failed", "Tried", "NotInPlace", "NotAt", "Premature", "Wrong", "FSSuppress",
                             "Unlock", "OnLock", "Hide", "Detect", "Suggest", "Aid", "Lose", "Degrade", "Indicator",
                             "DirOver", "OnL4OF02", "Deactivate", "ActivateSecond", "Leave", "CMissionScript"})
        if (name.find(part) != name.npos) return true;
    return false;
}

// Every condition that an action waits for, met or not
template <class F> void EachCondition(const CExpression* e, F&& use) {
    if (const auto* both = dynamic_cast<const CExpAnd*>(e)) {
        EachCondition(both->left.get(), use);
        EachCondition(both->right.get(), use);
    } else if (const auto* either = dynamic_cast<const CExpOr*>(e)) {
        EachCondition(either->left.get(), use);
        EachCondition(either->right.get(), use);
    } else if (const auto* no = dynamic_cast<const CExpNot*>(e)) {
        EachCondition(no->child.get(), use);
    } else if (e) {
        use(*e);
    }
}

}  // namespace

void MissingGoals(const CExpression* e, std::vector<PlayerGoal>* goals) {
    if (!e || e->Evaluate()) return;
    if (const auto* both = dynamic_cast<const CExpAnd*>(e)) {
        // (the exit of a lesson wants the cursor over it at the order as well: a man in the box after an order to a place
        // beside it leaves only that, and nothing would say so)
        const auto* box = dynamic_cast<const CBoxTrigger*>(both->right.get());
        if (box && box->Evaluate() && dynamic_cast<const CTrainingExitTrigger*>(both->left.get())) goals->push_back(box->Goal());
        MissingGoals(both->left.get(), goals);
        MissingGoals(both->right.get(), goals);
    } else if (const auto* either = dynamic_cast<const CExpOr*>(e)) {
        std::vector<PlayerGoal> left, right;
        MissingGoals(either->left.get(), &left);
        MissingGoals(either->right.get(), &right);
        const auto time = [](const auto& g) { return g.empty() || g.front().kind == PlayerGoal::Wait; };
        const auto& easier = time(left) || !time(right) ? left : right;
        goals->insert(goals->end(), easier.begin(), easier.end());
    } else if (const auto* no = dynamic_cast<const CExpNot*>(e)) {
        // (the button that opens the map closes it; soldier view lasts as long as its button)
        const auto kind = no->child->Goal().kind;
        if (kind == PlayerGoal::Gps) goals->push_back({PlayerGoal::Press, {}, kActR2});
        if (kind == PlayerGoal::SoldierView) goals->push_back({PlayerGoal::TeamView});
    } else {
        goals->push_back(e->Goal());
    }
}

std::vector<PlayerTask> LessonTasks() {
    std::vector<PlayerTask> tasks;
    CScriptManager::Get()->ForEachAction([&](uint32_t crc, const CCondition& cond) {
        const char* name = InvertCRC(crc);
        if (!name || !std::strstr(name, "Lesson")) return;
        PlayerTask task{name, {}};
        if (Watches(task.action)) return;
        MissingGoals(cond.get(), &task.goals);
        std::erase_if(task.goals, [](const PlayerGoal& g) { return g.kind == PlayerGoal::None || g.kind == PlayerGoal::Wait; });
        // First the team that it is about: with the other one chosen none of its buttons counts
        std::stable_partition(task.goals.begin(), task.goals.end(), [](const PlayerGoal& g) { return g.kind == PlayerGoal::Team; });
        if (!task.goals.empty()) tasks.push_back(std::move(task));
    });
    // (Lesson 5's box, its enemies)
    std::stable_partition(tasks.begin(), tasks.end(), [](const PlayerTask& t) {
        return t.action.find("OnBoxTrigger") == t.action.npos && t.action.find("Dead") == t.action.npos &&
               t.action.find("ShowCancelIcon") == t.action.npos;
    });
    // The order to take back is on its way: that before the place it leads to
    std::stable_partition(tasks.begin(), tasks.end(), [](const PlayerTask& t) { return t.action == "Lesson1::OnCanceled"; });
    return tasks;
}

std::vector<scene::Vec3> LessonLooks() {
    std::vector<scene::Vec3> places;
    CScriptManager::Get()->ForEachAction([&](uint32_t, const CCondition& cond) {
        EachCondition(cond.get(), [&](const CExpression& e) {
            if (const auto* camera = dynamic_cast<const CCameraDirectionTrigger*>(&e)) places.push_back(camera->point);
        });
    });
    return places;
}

std::optional<scene::Vec3> LessonSector() {
    std::optional<scene::Vec3> place;
    CScriptManager::Get()->ForEachAction([&](uint32_t, const CCondition& cond) {
        EachCondition(cond.get(), [&](const CExpression& e) {
            if (const auto goal = e.Goal(); goal.kind == PlayerGoal::Aim) place = goal.pos;
        });
    });
    if (place) return place;
    // (it waits for the fire sector to be opened first, and says only then where it is to be)
    bool opens = false;
    CScriptManager::Get()->ForEachAction([&](uint32_t crc, const CCondition&) {
        for (const char* name : {"LessonBase::OnFSExpectTargetFace", "Lesson4::OnSupExpectTargetFace"}) opens |= crc == CalcStrCRC(name);
    });
    if (opens)
        for (const auto& script : CScriptManager::Get()->Scripts())
            if (const auto* lesson = dynamic_cast<const LessonBase*>(script.get()); lesson && lesson->active) return lesson->m_fsTarget;
    return {};
}

bool LessonSuppresses() {
    bool waits = false;
    CScriptManager::Get()->ForEachAction([&](uint32_t crc, const CCondition&) {
        for (const char* name : {"Lesson4::OnSupExpectTargetFace", "Lesson4::OnSupExpectPHA", "Lesson4::OnSupComplete"}) waits |= crc == CalcStrCRC(name);
    });
    return waits;
}

std::vector<PlayerGoal> LessonPlaces() {
    std::vector<PlayerGoal> places;
    CScriptManager::Get()->ForEachAction([&](uint32_t, const CCondition& cond) {
        EachCondition(cond.get(), [&](const CExpression& e) {
            const auto goal = e.Goal();
            const auto same = [&](const PlayerGoal& g) { return std::hypot(g.pos.x - goal.pos.x, g.pos.y - goal.pos.y, g.pos.z - goal.pos.z) < .01f; };
            if (goal.kind == PlayerGoal::Cursor && std::none_of(places.begin(), places.end(), same)) places.push_back(goal);
        });
    });
    return places;
}

GuidedMove LessonMove() {
    GuidedMove m;
    CScriptManager::Get()->ForEachAction([&](uint32_t crc, const CCondition&) {
        if (crc == CalcStrCRC("LessonBase::OnCursorNotAtTRWaypoint")) m.placed = m.guided = true;
        if (crc == CalcStrCRC("LessonBase::OnCursorAtTRWaypoint")) m.guided = true;
    });
    return m;
}

std::vector<scene::Vec3> LessonTargets() {
    std::vector<scene::Vec3> all;
    CScriptManager::Get()->ForEachAction([&](uint32_t, const CCondition& cond) {
        std::vector<PlayerGoal> goals;
        MissingGoals(cond.get(), &goals);
        for (const auto& g : goals) {
            if (g.kind != PlayerGoal::Down) continue;
            scene::Vec3 p;
            if (g.actor) {
                if (!(g.actor->actorFlags & 2) || g.actor->side != 1) continue;
                p = g.actor->GetWorldPos();
            } else {
                const auto* prop = game::CPropManager::Get()->FindGenericProp(g.name);
                if (!prop || !prop->world || prop->node < 0 || !game::CTrainingManager::Get()->TrainingPropRaised(g.name)) continue;
                p = prop->world->World(prop->node).Translation();
            }
            all.push_back(p);
        }
    });
    return all;
}

std::optional<scene::Vec3> LessonTarget(const scene::Vec3& from) {
    std::optional<scene::Vec3> best;
    float nearest = 1e9f;
    for (const auto& p : LessonTargets())
        if (const float d = std::hypot(p.x - from.x, p.z - from.z); d < nearest) nearest = d, best = p;
    return best;
}

}  // namespace fsw::script
