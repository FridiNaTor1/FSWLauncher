#pragma once
// Dev-only scripted player (no counterpart in the original): FSW_DEV_PLAYER=<steps file> plays a mission with the
// orders a player can give (FSW_DEV_TEAMORDERS, dev_orders.h), fights whom the teams meet and writes every order to
// FSW_DEV_PLAYER_OUT. The list given back as FSW_DEV_TEAMORDERS is the same play again, on any machine that runs the
// same simulation.
// tools/routes/playthrough.py records and replays (notes/ROUTES.md "Whole missions").
//
// One step a line, # starts a comment. X Z are metres of the level, N is in thirtieths of a second.
//   go X Z [R]                both teams walk there one after the other; R metres are near enough (6)
//   go NAME [R]               to the trigger box or the spawn locator of that name
//   goa | gob | goc ...       only Alpha, Bravo or Charlie
//   obj [R]                   both teams to the first active objective
//   auto N [NAME]             to the active objectives one after the other, Charlie too, for at most N or until a
//                             script with NAME in its name has run
//   wait N
//   later N                   as wait, without the ticks of a scene in which the player has nothing to say
//   until NAME N              until a script with NAME in its name has run, at most N
//   pickup TEAM NAME          the team lifts the casualty
//   support TEAM [N]          the call for artillery, as soon as the mission offers it (within N) and a target can be marked
//   order ORDER               an order of FSW_DEV_TEAMORDERS without its tick (cover:1). What the HUD has no order for
//                             (kill, ko, set, warp ...) is refused
//   fight N                   enemies in sight are fought from where the teams stand for N (450), then the teams go
//                             around them in turns
//   range M                   ... within M metres (45)
//   hunt M N                  goes after every enemy within M metres (60), seen or not, for at most N
//   lesson [NAME]             plays a training lesson to its end (dev_pupil.h) or until a script NAME has run
//   pad S BUTTONS [LX LY RX RY]  holds buttons (cross,up or - for none) and the sticks for S seconds
//   await NAME                rests until a script NAME has run
//   place X Z                 the movement cursor there and Cross once (a man to pick up, the target of the support)
//   walk X Z                  the team in command goes there, sent with the movement cursor on the pad
//   expect STATE              the HUD is in it: team, move, aim, grenade, support, gps, soldier, soldieraim
//   try WHAT S BUTTONS [LX LY RX RY]  as pad, and WHAT has to move by it: camera, facing, aim, arc, map
//   try cursor S - X Z        ... the movement cursor (or the support's) towards the place
//   save                      writes a save point (Chapter 1: Kilo, else the report Romeo)
// The teams' rounds are filled up twice a minute; [developer] soldiers_cant_die keeps the men on their feet.
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "game/dev_orders.h"
#include "game/dev_pupil.h"

namespace fsw::game {

class CAISoldier;
class CAITeam;

class DevPlayer {
public:
    // for the run's mission of that number (its files separated by '|' in FSW_DEV_PLAYER), or none
    static std::unique_ptr<DevPlayer> Create(int mission);
    ~DevPlayer();
    // a script with that in its name has run
    static bool Ran(const std::string& name);
    // to the nearest place that the soldier can walk to; false: none
    static bool FindWay(CAISoldier& soldier, scene::Vec3* to);
    // how many of its steps the last player had done (another one goes on from there: runtime/vr_pupil.h)
    static size_t Done() { return s_done; }
    // before the tick's orders are applied: adds the player's own to them
    void Tick(int tick, float step, std::vector<DevTeamOrder>* orders);

private:
    struct Step {
        std::string verb;
        std::vector<std::string> args;
    };
    static constexpr int kPlaces = 48, kGivenUp = 1000;  // Tries()
    DevPlayer() = default;
    int Ticks(float n) const { return int(n * m_rate / 30 + .5f); }
    float Number(size_t i, float otherwise) const;
    void Give(const char* format, ...);
    bool Look(int team);
    void Fight();
    bool Launch(int team, const CAISoldier& enemy);
    bool CeaseFire();
    void Flank(const CAISoldier& enemy);
    void Hunt();
    bool Hunt(float nearest);
    void LogEnemies() const;
    int& Tries(uint32_t name);  // the places tried around an enemy
    void Next(const char* why);
    void Play();
    void Until();
    void Pickup();
    void Support();
    bool Lesson(float step);
    std::array<float, 3> Seen(const std::string& what) const;
    bool ChooseObjective();
    bool Fetch();
    bool AtObjective(const scene::Vec3& to);
    void Go();
    void LogFallen();
    void LogObjectives() const;

    std::unique_ptr<DevPupil> m_pupil;
    std::array<float, 3> m_before{};
    std::vector<Step> m_steps;
    size_t m_at = 0;
    static inline size_t s_done = 0;
    std::FILE* m_out = nullptr;
    std::vector<DevTeamOrder>* m_orders = nullptr;
    int m_tick = 0;
    float m_rate = 30;
    bool m_done = false;

    // the teams by their HUD number (1 Alpha, 2 Bravo, 3 Charlie)
    CAITeam* m_team[4]{};
    scene::Vec3 m_pos[4]{}, m_last[4]{};
    int m_still[4]{};
    int m_ordered[4] = {-10000, -10000, -10000, -10000};
    int m_looked = -1;

    // the present step
    int m_began = -1, m_phase = 0, m_tries = 0, m_moves = 0, m_lead = 1;
    // auto
    uint32_t m_goal = 0;
    std::vector<uint32_t> m_visited;
    int m_arrived = -1, m_idleFrom = -1, m_charlieTries = 0, m_fetched = 0;

    int m_sceneFrom = -1, m_ammoAt = -100000;
    int m_gaveAt = 0, m_silentAt = 0;  // the last order, the last word on why there is none
    // the fight
    int m_fightTicks = 450, m_fightFrom = -1, m_contactAt = -10000, m_flankAt = -10000, m_grenadeAt = 0, m_contacts = 0;
    int m_fired[3] = {-10000, -10000, -10000};
    float m_range = 45, m_enemyDistance[3]{};
    CAISoldier* m_enemy[3]{};
    uint32_t m_target[3]{};  // whom the team's fire order was for
    std::vector<std::pair<uint32_t, int>> m_enemies;
    std::vector<std::pair<uint32_t, bool>> m_fallen;
};

}  // namespace fsw::game
