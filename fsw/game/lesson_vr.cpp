#include "game/lesson_vr.h"
#include "dev_switch.h"
#include "game/hud_widgets.h"
#include "game/spatial_hud.h"
#include "main/location.h"
#include "main/menu_text.h"
#include "platform/xr_rifle.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

namespace fsw::xr::lesson {
bool handsMode() { return menutext::InHeadset()==menutext::Headset::Hands; }

// Some lines teach a control before the script raises a reminder
// picture. A visible reminder always takes priority over narration.
Prompt spoken(std::u16string_view text) {
    auto has=[&](auto phrase){return text.find(phrase)!=text.npos;};
    if (has(u"hold the Square")) return Item;
    if (has(u"hold the Triangle")) return Asset;
    if (has(u"hold the Circle")) return Cover;
    if (has(u"hold the X") || has(u"holding the X"))
        return has(u"suppress") && !has(u"bound") ? Suppress : Bound;
    if (has(u"R1 button")) return Soldier;
    if (has(u"L1 button")) return Zoom;
    if (has(u"L2 button")) return Report;
    if (has(u"R2 button")) return GPS;
    if (has(u"Triangle button")) return Switch;
    if (has(u"Square button")) return Target;
    if (has(u"Circle button")) return Cancel;
    if (has(u"right analog stick")) return Camera;
    if (has(u"left analog stick")) return Move;
    if (has(u"X button")) return Action;
    if (has(u"right on the directional")) return Right;
    if (has(u"left on the directional")) return Left;
    if (has(u"down on the directional") || has(u"down directional")) return Down;
    if (has(u"up on the directional")) return Up;
    return Count;
}

// Substitute in the view, before word wrapping. Neither the LNG table
// nor the script's objective strings change.
std::u16string wording(std::u16string_view source,bool hands) {
    std::u16string text(source);
    const auto put=[&](std::u16string_view fragment,std::u16string_view to) {
        for (size_t i=0;(i=text.find(fragment,i))!=text.npos;i+=to.size()) text.replace(i,fragment.size(),to);
    };
    auto change=[&](std::u16string_view fragment,const char16_t* hand,const char16_t* pad) {
        std::u16string indexText;
        if (!hands && indexButtons) {
            for (auto p=pad;*p;++p) {
                if (*p==u'X') indexText+=u"left A";
                else if (*p==u'Y') indexText+=u"left B";
                else if (*p==u'A' && !p[1]) indexText+=u"right A";
                else if (*p==u'B' && !p[1]) indexText+=u"right B";
                else indexText+=*p;
            }
        }
        put(fragment,hands ? hand : indexButtons ? indexText.c_str() : pad);
    };
    // What a button means changes from line to line, and so does the sign
    static constexpr const char16_t* signs[][2]={
        {u"use the right analog stick.",u"look around you."},
        {u"Moving the right analog stick left or right",u"Turning your head left or right"},
        {u"Pushing up or down tilts it",u"Looking up or down tilts it"},
        {u"Moving up or down tilts it",u"Looking up or down tilts it"},
        {u"press the X button to give the order",u"stretch your arm out that way, hand flat, to give the order"},
        {u"by looking that way and pressing the X button",u"by looking that way and stretching your arm out, hand flat"},
        {u"move the camera around with the right analog stick",u"look around"},
        {u"press the X button. Let's take a look",u"poke PAGE. Let's take a look"},
        {u"Press the X button to view your mission objectives",u"Poke PAGE to view your mission objectives"},
        {u"Press the Circle button to return to the GPS screen",u"Poke EXIT to put the GPS away"},
        {u"Press the Circle button to close the GPS",u"Poke EXIT to close the GPS"},
        {u"by moving the left analog stick in any direction",u"by pointing at the ground"},
        {u"Move the left analog stick to control the movement cursor",u"Point to where you want the movement cursor"},
        {u"position your movement cursor over the location and press the X button",u"point at the location and pinch to mark it, then raise your arm and swing it forward"},
        {u"As you move the left analog stick",u"As you move your hand"},
        {u"Press the X button to send Alpha Team to the designated location",u"Mark the designated location with a pinch, raise your arm and swing it forward to send Alpha Team there"},
        {u"Press the X button to send your team to the corner",u"Raise your arm and swing it forward to send your team to the corner"},
        {u"match selections on your directional buttons. Press the directional buttons in the direction indicated",u"match the keys on your wrist. Poke the key that is indicated"},
        {u"press the Circle button to stop your team",u"raise your open hand to stop your team"},
        {u"press the Square button and let's put",u"point at them, pinch, and let's put"},
        {u"press the X button to give the fire order",u"hold your arm level and sweep it from side to side to give the fire order"},
        {u"on him with the L1 button",u"on him with your binoculars"},
        {u"As long as you hold down the R1 button",u"As long as ONE is on"},
        {u"Use the right analog stick to rotate the camera",u"Look around you to rotate the camera"},
        {u"Move the right analog stick to rotate the camera",u"Look around you to rotate the camera"},
        {u"use the right analog stick to look around the corner",u"look around the corner"},
        {u"by pressing right on the directional buttons",u"by poking R"},
        {u"by pressing left on the directional buttons",u"by poking AR"},
        {u"of your throw with the left analog stick",u"of your throw by pointing"},
        {u"Pushing up or down increases",u"Farther or nearer increases"},
        {u"Moving up or down increases",u"Farther or nearer increases"},
        {u"Up or down increases",u"Farther or nearer increases"},
        {u"at the target, then press the X button to deploy it",u"at the target, pinch to hold it there, then draw your arm back and throw"},
        {u"at the target, then press the X button to throw it",u"at the target, pinch to hold it there, then draw your arm back and throw"},
        {u"over the target, then press the X button to deploy",u"over the target, pinch to hold it there, then sweep your arm from side to side to fire"},
        {u"to select the M203, and press the X button to fire",u"to select the M203, mark the target with a pinch and sweep your arm to fire"},
        {u"To confirm the fire sector, press the X button",u"To confirm the fire sector, sweep your arm from side to side"},
        {u"press the X button and watch your Automatic Rifleman",u"sweep your arm and watch your Automatic Rifleman"},
        {u"press the Square button to request a recon flight",u"poke REQUEST RECON to request a recon flight"},
        {u"To order suppression fire, you have to press and hold the X button",u"To order suppression fire, you have to go on sweeping your arm"},
        {u"bring up the target cursor then press and hold the X button",u"point at the enemy and pinch, then go on sweeping your arm"},
        {u"then press and hold the X button to issue the supp",u"then go on sweeping your arm to issue the supp"},
        {u"Press the Square button to bring up the grenade cursor",u"Hold the center key on your wrist to bring up the grenade cursor"},
        {u"Press and hold the Circle button, then press right on the directional buttons",u"Hold the center key on your wrist, then poke SMOKE"},
        {u"put the cursor over him. You'll see the aid icon appear. Press the X button",u"point at him and pinch. You'll see the aid icon appear. Raise your arm and swing it forward"},
        {u"put the cursor over him. You'll see the aid icon appear. Then press the X button",u"point at him and pinch. You'll see the aid icon appear. Then raise your arm and swing it forward"},
        {u"by putting the movement cursor under the CASEVAC, then press the X button",u"by marking a place under the CASEVAC with a pinch, then raise your arm and swing it forward"},
        {u"by putting the movement cursor under the CASEVAC, then pressing the X button",u"by marking a place under the CASEVAC with a pinch, then raising your arm and swinging it forward"},
    };
    if (hands) for (const auto& [from,to]:signs) put(from,to);
    // (what stood in the screen's corner is over the place here, spatial::Symbol)
    put(u"on the bottom right of your screen",u"above the place");
    put(u"on the bottom right corner of your HUD",u"above it");
    change(u"Press and hold the Triangle button",u"Poke CHARLIE",u"Hold Y");
    change(u"Press and hold the Circle button",u"Raise your arm to the side and swing it down",u"Hold B");
    change(u"Press and hold the R1 button",u"Poke ONE on your wrist",u"Hold X");
    change(u"keep holding the R1 button",u"leave ONE on",u"keep holding X");
    change(u"press and hold down the R1 button",u"poke ONE on your wrist",u"hold X");
    change(u"Hold down the R1 button",u"Poke ONE on your wrist",u"Hold X");
    change(u"hold down the R1 button",u"poke ONE on your wrist",u"hold X");
    change(u"Release the R1 button",u"Poke ONE again",u"Release X");
    change(u"press and hold the L1 button",u"raise the binoculars to your eyes",u"hold the left trigger");
    change(u"hold the L1 button",u"raise the binoculars to your eyes",u"hold the left trigger");
    change(u"Releasing the L1 button",u"Lowering them",u"Releasing the left trigger");
    change(u"Press the L2 button",u"Grab at your left ear",u"Squeeze at your left ear");
    change(u"press the L2 button",u"grab at your left ear",u"squeeze at your left ear");
    change(u"pressing the L2 button",u"grabbing at your left ear",u"squeezing at your left ear");
    change(u"Press the R2 button",u"Grab at your left hip",u"Squeeze at your left hip");
    change(u"pressing the R2 button",u"grabbing at your left hip",u"squeezing at your left hip");
    change(u"Press the Triangle button",u"Poke the other team on your wrist",u"Tap Y");
    change(u"press the Triangle button",u"poke the other team on your wrist",u"tap Y");
    change(u"pressing the Circle button",u"raising your open hand",u"pressing B");
    change(u"press and release the X button",u"sweep your arm once",u"tap the right trigger");
    change(u"pressing and holding the X button",u"sweeping your arm again and again",u"holding the right trigger");
    change(u"press and hold the X button",u"tap your helmet twice",u"hold the right trigger");
    change(u"press and hold the Circle button",u"raise your arm to the side and swing it down",u"hold B");
    change(u"Press and hold the Square button",u"Hold the center key on your wrist",u"Hold A");
    change(u"press and hold the Square button",u"hold the center key on your wrist",u"hold A");
    change(u"press and hold the Triangle button",u"poke Charlie",u"hold Y");
    change(u"press and hold the R1 button",u"poke ONE on your wrist",u"hold X");
    change(u"press up on the Directional button",u"poke SUPPORT",u"poke SUPPORT");
    change(u"pulling and holding the L1 button",u"raising the binoculars to your eyes",u"holding the left trigger");
    change(u"Pressing the R2 button",u"Grabbing at your left hip",u"Squeezing at your left hip");
    change(u"The X button toggles",u"PAGE toggles",u"The right trigger toggles");
    change(u"pressing the Square button",u"pointing at them and pinching",u"pressing A");
    change(u"pressing the X button",u"giving the sign",u"pulling the right trigger");
    change(u"Press the Square button",u"Point and pinch",u"Press A");
    change(u"press the Square button",u"point and pinch",u"press A");
    change(u"Press the Circle button",u"Raise your open hand",u"Press B");
    change(u"press the Circle button",u"raise your open hand",u"press B");
    change(u"press the X button",u"pinch",u"pull the right trigger");
    change(u"Press the X button",u"Pinch",u"Pull the right trigger");
    change(u"move the left analog stick",u"point",u"move the left stick");
    change(u"right analog stick",u"turn of your head",u"right stick");
    change(u"left analog stick",u"pointing hand",u"left stick");
    change(u"press the down directional button",u"poke M203",u"poke M203");
    change(u"press down on the directional buttons",u"poke M203",u"poke M203");
    change(u"Press right on the directional buttons",u"Poke SMOKE",u"Poke SMOKE");
    change(u"press right on the directional buttons",u"poke SMOKE",u"poke SMOKE");
    change(u"press up on the directional buttons",u"poke SUPPORT",u"poke SUPPORT");
    change(u"directional button HUD",u"wrist keys",u"wrist keys");
    change(u"directional buttons",u"wrist keys",u"wrist keys");
    change(u"directional button",u"wrist key",u"wrist key");
    change(u"L2 button",u"grab at your left ear",u"left ear squeeze");
    change(u"L1 button",u"binoculars",u"left trigger");
    change(u"R1 button",u"key ONE",u"X");
    change(u"R2 button",u"grab at your hip",u"hip squeeze");
    change(u"Triangle button",u"key of the team",u"Y");
    change(u"Square button",u"center key",u"A");
    change(u"Circle button",u"open hand",u"B");
    change(u"X button",u"pinch",u"right trigger");
    return text;
}

std::u16string words(Prompt prompt,bool hands) {
    const char* text=hands ? guides[prompt].hands : controller(prompt);
    if (!text) return {};
    const char16_t* own=menutext::Translate(std::string_view(text));
    return own ? std::u16string(own) : std::u16string(text,text+std::strlen(text));
}

void draw(render::DisplayList& list,Prompt id) {
    const auto& sample=displaySample;
    showing=id;
    if (!sample.focused) return;
    // Presentation-only rehearsal of a sequence of pictures. The
    // simulation and input locks still see ordinary joint or pad input.
    for (auto row=fsw::DevSwitch("FSW_DEV_XR_LESSON");row;) {
        int first,last,n;
        if (std::sscanf(row,"%d,%d,%d",&first,&last,&n)==3 && sample.frame>=first &&
            sample.frame<=last && unsigned(n)<Count) showing=id=Prompt(n);
        auto next=std::strchr(row,';');
        row=next ? next+1 : nullptr;
    }
    if (id==Count) return;
    const auto text=words(id,handsMode());
    const auto f=game::HUDInfoText().font;
    if (text.empty() || !f.font || !f.surface) return;
    if (static Prompt last=Count; id!=std::exchange(last,id) && fsw::DevSwitch("FSW_DEV_XR_LOG"))
        std::fprintf(stderr,"XR lesson %d %d %s\n",sample.frame,int(id),handsMode() ? guides[id].hands : controller(id));
    std::vector<Font::Vertex> v;
    f.font->Draw(v,0,0,reinterpret_cast<const uint16_t*>(text.c_str()),unsigned(text.size()),0xffffd375);
    if (v.empty()) return;
    float w=0,h=0;
    for (auto& p:v) w=std::max(w,p.x), h=std::max(h,p.y);
    render::DisplayList card;
    render::Material2D fill;
    fill.space=render::Space2D::Frame;
    fill.blend.enable=true;
    render::DrawQuad2D(card,fill,-9,-5,w+9,h+5,0,0,1,1,0xe613211d);
    render::DrawQuad2D(card,fill,-9,-5,-6,h+5,0,0,1,1,0xffffd375);
    auto ink=f.surface->material;
    ink.space=render::Space2D::Frame;
    ink.blend.enable=true;
    render::DrawTriangles2D(card,ink,v.data(),v.size());
    float size=std::min(.00135f,.29f/(w+18))/magnification;
    // A card at the left below what he looks at; above the GPS while he reads that
    auto board=game::spatial::facing(TransformPoint({(gpsOpen ? (gpsHand ? -.29f : .29f) : -.17f)/magnification,
                                                     (gpsOpen ? .072f : -.130f)/magnification,-.64f},game::spatial::head()));
    if (rifleControl.raised && !gpsOpen) {
        // On one board with the rounds in his rifle, over them, so that both turn alike when he looks down at his belt (theirs is further away)
        size*=1.35f;
        board=Mul(frame({1,0,0},{0,1,0},{0,0,1},{-.034f+(w*.5f+9)*size,.041f+(h*.5f+5)*size,0}),game::spatial::roundsBoard());
    }
    game::spatial::whole(list,card,board,size,w*.5f,h*.5f);
}
} // namespace fsw::xr::lesson
