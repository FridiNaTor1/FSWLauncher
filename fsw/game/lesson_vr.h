#pragma once
// The lessons' words in a headset: what the instructor waits for, as the hands do it (the signs: platform/xr_signs.h) or as the controllers do
#include "platform/xr_input.h"
#include "platform/xr_signs.h"
#include <string>
#include <string_view>

namespace fsw::render { class DisplayList; }
namespace fsw::xr::lesson {
// SetupAllIcons 0x1e18e80. Movement and Action are shared by multiple
// lessons. The Bound picture also means sustained fire in target mode.
enum Prompt {
    Bound, Asset, Item, Action, Cancel, Report, GPS, Switch, Cover, Target,
    Down, Right, Left, Up, Zoom, Soldier, Camera, Move, North, South, East, West, PictureCount,
    Mark=PictureCount, Face, Fire, Suppress, CeaseFire, Unmark, Throw, Aim, Page, Close, Help, Recon, Pan, MapZoom,
    Frag, Smoke, Launcher, Support, Swing, Drop, Pause, WristAim, WristOK,
    Navigate, Select, Return, Shoulder, Shoot, Magazine, Dial, PressKey, Optics, Count
};
struct Guide {
    const char* icon;      // the original's picture
    const char* hands;
    const char* touch;     // null: only hands do that
    Sign sign=Sign::None;
    int tile=-1;           // a key at the wrist
};
inline constexpr Guide guides[]={
    {"BUTTON_BOUND","Tap your helmet twice","Hold right trigger",Sign::Bound},
    {"BUTTON_THIRDASSET","Poke Charlie","Hold Y",{},7},
    {"BUTTON_GRENADECURSOR","Hold the center key","Hold A",{},4},
    {"BUTTON_ACTION","Arm up, swing it forward","Right trigger",Sign::MoveOut},
    {"BUTTON_CANCEL","Raise your open hand","B",Sign::Halt},
    {"BUTTON_REPORT","Fist to left ear","Squeeze at left ear"},
    {"BUTTON_GPS","Grab at left hip, lift","Squeeze at left hip"},
    {"BUTTON_SWITCH","Poke other team","Tap Y",{},6},
    {"BUTTON_TAKECOVER","Arm high aside, swing it down","Hold B",Sign::Cover},
    {"BUTTON_TARGET","Point at them, then pinch","A"},
    {"DPAD_DOWN","Poke G","Poke G",{},1},
    {"DPAD_RIGHT","Poke R","Poke R",{},3},
    {"DPAD_LEFT","Poke AR","Poke AR",{},2},
    {"DPAD_UP","Poke TL","Poke TL",{},0},
    {"TRIGGER_SECONDARY","Binoculars to your eyes","Left trigger"},
    {"TRIGGER_PRIMARY","Poke ONE","Hold X",{},9},
    {"ANALOG_CAMERA","Look round","Right stick"},
    {"ANALOG_MOVEMENT","Point at the ground","Left stick"},
    {"FaceNorth","Look north, arm out that way","Right stick / north",Sign::Face},
    {"FaceSouth","Look south, arm out that way","Right stick / south",Sign::Face},
    {"FaceEast","Look east, arm out that way","Right stick / east",Sign::Face},
    {"FaceWest","Look west, arm out that way","Right stick / west",Sign::Face},
    {nullptr,"Point there, then pinch","Thumb on right stick"},
    {nullptr,"Arm out that way, hand flat","Click right stick",Sign::Face},
    {nullptr,"Arm level, sweep it","Right trigger",Sign::Fire},
    {nullptr,"Go on sweeping your arm","Hold right trigger",Sign::Fire},
    {nullptr,"Hand before your face, up and down","B",Sign::CeaseFire},
    {nullptr,"Cross your wrists",nullptr,Sign::Cancel},
    {nullptr,"Arm back, then throw","Right trigger",Sign::Throw},
    {nullptr,"Point to aim","Left stick to aim"},
    {nullptr,"Poke PAGE","Right trigger"},
    {nullptr,"Poke EXIT","B to close"},
    {nullptr,"Poke HELP","Y"},
    {nullptr,"Poke RECON","A"},
    {nullptr,"Drag the map","Free stick"},
    {nullptr,"Tap the map","Left trigger / squeeze"},
    {nullptr,"Poke FRAG","Poke FRAG",{},2},
    {nullptr,"Poke SMOKE","Poke SMOKE",{},3},
    {nullptr,"Poke M203","Poke M203",{},1},
    {nullptr,"Poke SUPPORT","Poke SUPPORT",{},0},
    {nullptr,"Pinch, turn the hand","Hold trigger and turn"},
    {nullptr,"Make a fist","B"},
    {nullptr,"Poke II","Menu / both sticks",{},8},
    {nullptr,"Poke the center","A",{},4},
    {nullptr,"Poke OK","Right trigger",{},10},
    {nullptr,"Point either index","Left stick"},
    {nullptr,"Pinch or drag","Right trigger"},
    {nullptr,"Pinch Back","Y"},
    {nullptr,"Both hands ahead, as on a rifle","Raise right grip"},
    {nullptr,"Curl right index","Right trigger"},
    {nullptr,"Left hand to the belt and back","Right A"},
    {nullptr,"Pinch and twist","Grip and twist"},
    {nullptr,"Poke a key","Touch with tip"},
    {nullptr,"Grab at the chest","Left grip at belt"},
};
static_assert(std::size(guides)==Count);
inline const char* controller(Prompt id) {
    if (indexButtons) {
        if (id==Switch) return "Tap left B";
        if (id==Asset) return "Hold left B";
        if (id==Soldier) return "Hold left A";
        if (id==Item) return "Hold right A";
        if (id==Help) return "Left B";
        if (id==Pause) return "Click both sticks";
        if (id==Return) return "Left B";
        if (id==Target || id==Recon || id==WristAim) return "Right A";
        if (id==Cover) return "Hold right B";
        if (id==Cancel || id==CeaseFire || id==Close || id==Drop) return "Right B";
    }
    return guides[id].touch;
}
inline Prompt lookup(std::string_view name) {
    if (name.size()<10 || name.front()!='p' || name.substr(name.size()-8)!="Icon.tga") return Count;
    name=name.substr(1,name.size()-9);
    for (int i=0;i<PictureCount;++i)
        if (name==guides[i].icon) return Prompt(i);
    return Count;
}

// What the script waits for, once a tick from its goals (runtime/vr_commands.h)
struct Asks {
    bool on=false;             // it does
    Prompt prompt=Count;       // the first of it that the player can do now; Count: only the picture knows
    Sign sign=Sign::None;
    bool marked=false;         // a place has been shown
    bool done=false;           // the last of it has just been done, or he is about it: nothing to say
    bool did=false;            // it has just been done
    bool placed=false;
    Vec3 at;                   // what it is about, in the level: a place, or something far away in the direction that is meant
    bool first=false;          // a wounded man to be lifted or brought to the medic, or the target of the support
    bool wrong=false;          // the player has just meant another place
};
inline Asks asks;
inline Prompt showing=Count;   // whose words the player reads (draw)

// The picture's meaning where the player is now
inline Prompt context(Prompt p,bool target,bool map,bool items,bool hands,const Asks& now) {
    if (map) switch (p) {
        case Action: return Page;
        case Cancel: return Close;
        case Switch: return Help;
        case Target: return Recon;
        case Zoom: return MapZoom;
        default: if (p==Camera || (p>=North && p<=West)) return Pan;
    }
    if (p==Bound && target) return Suppress;
    if (target && (p==Move || (p>=North && p<=West))) return Aim;
    if (items && p>=Down && p<=Up) {
        constexpr Prompt item[]={Launcher,Smoke,Frag,Support};
        return item[p-Down];
    }
    if (p==Action) {
        if (target || now.sign==Sign::Fire) return Fire;
        if (now.sign==Sign::Face) return Face;
    }
    // (the place first, then the sign that sends the team there)
    if (hands && (p==Action || p==Bound || p==Move) && !now.marked) return Mark;
    if (hands && p==Move && now.sign==Sign::MoveOut) return Action;
    return p;
}
inline int key(Prompt p) {
    return p==Switch && currentTeam!=1 ? 5 : guides[p].tile;
}
std::u16string wording(std::u16string_view text,bool hands);
Prompt spoken(std::u16string_view text);
bool handsMode();
std::u16string words(Prompt prompt,bool hands);
void draw(render::DisplayList& list,Prompt prompt);
}
