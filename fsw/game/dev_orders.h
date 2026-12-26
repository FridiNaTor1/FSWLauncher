#pragma once
// Dev-only scripted soldier orders (no counterpart in the original): until the AI that gives the orders is ported
// (CAISoldier / the commands of the HUD), FSW_DEV_ORDERS hands paths to soldiers through CSoldier::SetPath, the
// entry point the AI uses, at given ticks of the mission. The same orders drive the PCSX2 reference
// (tools/pcsx2/setpath.py calls the game's own SetPath with them), so a run of ours and a PCSX2 trace can be compared.
//
//   FSW_DEV_ORDERS="TICK:SOLDIER:MOVE:IDLE:DX,DZ:X,Y,Z/X,Y,Z/...[:short];..."
//     TICK     the mission's logic tick (0 = the first) the order is given in, before the objects' update
//     SOLDIER  the human's index in creation order (the PS2 table 0x711a90)
//     MOVE     TMovePosture (0 walk, 1 run, ...), IDLE the TIdlePosture to stop in
//     DX,DZ    the heading to stop in; then the path's points; "short" = SetPath's bool
#include <string>
#include <vector>

#include "scene/anim.h"

namespace fsw::game {

class GameSimWorld;

struct DevOrder {
    int tick = 0, soldier = 0, move = 0, idle = 0;
    float dx = 0, dz = 1;
    std::vector<scene::Vec3> points;
    bool shortMove = false;
};

// false (and nothing added) on a malformed spec
bool ParseDevOrders(const char* spec, std::vector<DevOrder>* out);
// the orders of `tick`; returns how many reached a soldier through SetPath
int ApplyDevOrders(GameSimWorld& sim, const std::vector<DevOrder>& orders, int tick);

// Dev-only team orders for headless checks (no counterpart in the original): FSW_DEV_TEAMORDERS gives the AI the
// HUD's own orders (CAIManager::HandleCommandOrder, the MCommandOrder the movement cursor sends) at given ticks of
// the run's first mission and each loss retry (an ordinary checkpoint reload does not replay them).
//
//   FSW_DEV_TEAMORDERS="TICK:move:TEAM:X,Y,Z;TICK:pickup:TEAM:NAME;TICK:ko:NAME;TICK:where;..."
//     move     a move order of the UI team (1 Alpha, 2 Bravo) to the point
//     pickup   the special order on the named casualty (the cursor over a downed soldier)
//     ko       the named soldier is knocked out (QueueDamageState(4)); kill: dead (QueueDamageState(6))
//     fire     TICK:fire:TEAM:TYPE:X,Y,Z a fire order (TYPE 0 fire point, 1 suppress) at the point, aimed from the
//              team leader (CAIManager::HandleFireOrder, as the HUD's targeting sends it)
//     ammo     TICK:ammo:TEAM:N[:ITEM] sets the team's rounds (CInvenManager's team inventory, item 0), or with ITEM its
//              frag (1), smoke (2) or launcher (4) grenades
//     launch   TICK:launch:TEAM:X,Y,Z the grenadier fires his launcher at the point, aimed from his eyes (the grenade
//              cursor's M203: CAIManager::HandleSoldierFireOrder)
//     set      TICK:set:NAME sets the scripts' manual triggers of that name (CScriptManager::SetManualTrigger)
//     warp     TICK:warp:TEAM:X,Y,Z puts the team's soldiers at the point, 1 m apart along x (SetCurrPosition, as a
//              checkpoint load places them): a fast way to a scripted moment far from the start
//     support  TICK:support:TEAM: the indirect fire call as the HUD confirms it for the team (the cursor's
//              support caller and request; CSpecialAssetTrigger sees it)
//     vkill    TICK:vkill:NAME: the named vehicle is killed as a script kills it (CVehicleScript::Kill: the smoke
//              when the chapter loaded one)
//     vhit     TICK:vhit:NAME: the named vehicle counts one artillery hit (+0x268, as an explosion of type 4 and up
//              in InflictDamage; CVehicleDamageTrigger sees it)
//     where    the log gets every US soldier's name, team and position
//     cancel   TICK:cancel:TEAM: the HUD's cancel press for the team
//     view     TICK:view:TEAM: the HUD changes to the team (Triangle), and the camera with it
//     cover    TICK:cover:TEAM: the team's Take Cover order (Circle held; MTakeCoverOrder)
//     fallback TICK:fallback:TEAM:X,Y,Z: the fallback order along the direction (MFallbackOrder, the network
//              command 14 the PS2 only receives)
//     grenade  TICK:grenade:TEAM:ROLE:ITEM:YAW:POWER the throw the HUD sends from the grenade cursor (CHUDCmd::
//              SendGrenadeOrder 0x1f2b10 -> MGrenadeOrder): the team's soldier of that role aims ITEM (1 frag, 2 smoke)
//              along YAW (radians, as the cursor's +0x37c: 0 = +x, pi/2 = +z) at POWER (0..1, the stick's); the
//              cursor's arc gives the order, and the log line carries its fields for tools/pcsx2/teamorders.py
//              (TICK:grenade:TEAM:ROLE:ITEM:CODE:HIGH:START:VELOCITY:END, the same packet)
//     bound    TICK:bound:TEAM:TYPE:X,Y,Z:TX,TY,TZ a bounding move to X,Y,Z covering the target point (TYPE 0 fire
//              point, 1 suppress), the box aimed from the team leader as for fire
// In a co-op session (coop::QueuedOrders) the orders the HUD sends (move, bound, pickup, fire, cancel, cover,
// fallback, grenade) go through coop::Queue like the HUD's, so both machines run them on the same turn; give each
// side only its own teams (host 1 / 3, guest 2). The others (ko, ammo, set, warp, support, vkill) act on the local
// game only (a desync in co-op).
struct DevTeamOrder {
    int tick = 0;
    enum Kind { Move, Pickup, KnockOut, Ammo, Fire, Where, Cancel, Who, Cam, Cover, Fallback, Set, Warp, Grenade, Support,
                VehicleKill, VehicleHit, Bound, View, Launch } kind = Move;
    int count = 0;
    int team = 1;
    scene::Vec3 pos, target;
    std::string name;
    int role = 0;  // of the thrower; the item of ammo
    float yaw = 0, power = .7f;
};
bool ParseDevTeamOrders(const char* spec, std::vector<DevTeamOrder>* out);
void ApplyDevTeamOrders(const std::vector<DevTeamOrder>& orders, int tick);

}  // namespace fsw::game
