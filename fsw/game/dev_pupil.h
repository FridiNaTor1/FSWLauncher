#pragma once
// Dev-only pupil for the training lessons (no counterpart in the original), the steps `lesson`, `pad`,
// `walk` and `place` of dev_player.h: asks the
// lesson's waiting script actions what they wait for (PlayerGoal, script/expression.h) and does that with a pad: buttons,
// sticks, the cursors and the camera, as the instructor says. Nothing here moves a man, an enemy or the script itself.
// The runtime puts Pad() into the frame's input.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "game/dev_hands.h"
#include "platform/input_frame.h"
#include "scene/scene_math.h"
#include "script/player_goals.h"

namespace fsw::game {

class DevPupil {
public:
    DevPupil() { s_present = this; }
    ~DevPupil() { if (s_present == this) s_present = nullptr; }
    void Tick(int tick, float step);
    // The steps `pad` and `walk`: buttons and sticks held as told; the team in command to the place with the movement
    // cursor (true: it stands there)
    void Hold(int tick, float step, const std::string& buttons, const float (&sticks)[4], bool hold = false);
    void Point(scene::Vec3 place) { m_place = place, m_hasPlace = true; }  // (after Hold: where the finger or the mouse goes)
    bool Walk(int tick, float step, scene::Vec3 to, bool first);
    bool Place(int tick, float step, scene::Vec3 to, bool first);  // `place`: the cursor there and Cross
    void Rest();
    static void Leave() { s_present = nullptr; }  // (another one goes on: runtime/vr_pupil.h)
    // the pad while a pupil has a lesson, or null
    static const input::PadState* Pad() { return s_present ? &s_present->m_pad : nullptr; }
    // the same with what other hands (dev_hands.h) need to know: a button for its hold action, the cursor's place
    static hands::Wish Wish() {
        return {s_present->m_pad, s_present->m_long, s_present->m_hasPlace ? &s_present->m_place : nullptr, s_present->m_tick};
    }

private:
    using Goal = script::PlayerGoal;
    using Task = script::PlayerTask;
    void Begin(int tick, float step);
    int Ticks(float seconds) const { return int(seconds * m_rate + .5f); }
    std::vector<Task> Tasks() const;
    void Work(const std::vector<Task>& tasks);
    bool Reach(const Goal& goal);
    void Press(uint16_t button, float hold = .1f, float pause = .5f);
    bool PressAction(int action);
    bool Turn(const scene::Vec3& to, float cosine);
    bool AimAt(const scene::Vec3& to);
    bool Throw(const scene::Vec3& to);
    bool PlaceCursor(const scene::Vec3& to);
    bool SendTo(const scene::Vec3& to);
    bool Shoot(const script::PlayerGoal& goal);
    bool TargetPlace(scene::Vec3* to) const;
    void Stick(bool left, float x, float y);

    static DevPupil* s_present;
    input::PadState m_pad;
    int m_tick = 0;
    float m_rate = 60;
    // the button held at the moment and the pause after it
    uint16_t m_button = 0;
    bool m_long = false;
    scene::Vec3 m_place;
    bool m_hasPlace = false;
    scene::Vec3 m_fix{};
    int m_vain = 0;  // (orders from the same place)
    scene::Vec3 m_sentFrom{};
    float m_aside = 1;  // (held at a corner: the side to try, and since when and where)
    scene::Vec3 m_anchor{};
    int m_anchorAt = 0;
    int m_movedAt = 0, m_aroundUntil = 0, m_openAt = 0;  // (hands: the cursor's last move, the way around until then)
    int m_holdUntil = 0, m_pauseUntil = 0;
    // the zoom or the view of a soldier, held on while something else is done
    uint16_t m_view = 0;
    int m_viewUntil = 0;
    // what the instructor wants the target cursor on
    scene::Vec3 m_aim;
    int m_aimedAt = -100000;
    std::string m_goal, m_told;
    scene::Vec3 m_cursorAt;
    float m_push = 0;
    int m_stuckAt = 0;
    // the instructor waits for the movement cursor at his place, and it is there
    bool m_guided = false, m_placed = false;
    int m_orders = 0;                  // to the present goal
    int m_since = 0;  // when the present goal began
    int m_sentAt = -100000, m_shotAt = -100000, m_nearAt = -1, m_steerAt = -100000, m_tries = 0;
};

}  // namespace fsw::game
