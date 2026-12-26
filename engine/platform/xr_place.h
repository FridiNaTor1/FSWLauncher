#pragma once
// How high the player's eyes are in the level, and where he stands in it when he walks about his room.
//
// Standing, a metre is a metre: his eyes are as far above the ground at the soldier's feet as they are above his own
// floor. Seated, they are at the height of the soldier's stance (game/vr_stand.h), and his own movements add to it.
#include "scene/body_pose.h"
#include <optional>

namespace fsw::xr {
using scene::Vec3;

struct Place {
    static constexpr float kNoFloor=1.66f;  // a runtime without a floor: he stands when the middle is measured
    Vec3 centre{};       // LOCAL: the middle of his room at the height of his eyes, when it was measured
    float floor=0;       // LOCAL
    bool floorKnown=false;
    Vec3 origin{};       // the level: where the middle is in `displaySample.reference`
    float tall=scene::body::kStandingEyes;  // his eyes above the floor when he stands upright, as far as is known

    // `at`: the floor's height, if the runtime knows it
    void measure(Vec3 head,std::optional<float> at) {
        centre=head;
        floorKnown=at && head.y-*at>.45f && head.y-*at<2.3f;
        floor=floorKnown ? *at : head.y-kNoFloor;
        const float eyes=head.y-floor;
        // (who sits, kneels or lies while it is measured is not a small man)
        tall=eyes>1.35f ? std::min(eyes,2.1f) : std::max(tall,scene::body::kStandingEyes);
    }
    // The eyes' height above the ground at the middle
    float eyes() const { return centre.y-floor; }
    // Nobody is taller than he is: he was not upright before. (A jump is not a man who gets up.)
    void look(Vec3 head,float dt) {
        const float eyes=head.y-floor;
        if (eyes>tall && eyes<2.15f) tall=std::min(eyes,tall+.35f*dt);
    }
    // While the soldier travels `way` metres, the player's own way from the middle of his room fades: a fifth of the
    // soldier's way at the most, which nobody feels in it. Standing still it stays, however far that is.
    void travel(Vec3 head,float way) {
        const Vec3 out{head.x-centre.x,0,head.z-centre.z};
        const float far=scene::ik::distance(out), over=far-.12f;
        if (over<=0 || !(way>0)) return;
        centre=centre+out*(std::min(over,.2f*way)/far);
    }
    void recentre(Vec3 head) { centre.x=head.x; centre.z=head.z; }
};
inline Place place;

// The dark rim while the soldier travels: from his speed, evenly
struct Rim {
    float value=0;
    float update(float speed,float dt) {
        const float goal=std::clamp(speed*.2f,0.f,.7f);
        return value+=(goal-value)*(1-std::exp(-dt*(goal>value ? 9.f : 4.f)));
    }
};
} // namespace fsw::xr
