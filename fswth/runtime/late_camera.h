#pragma once
// The mouse's newest motion in the very next picture. The original (its PC version too) reads the mouse, turns the camera
// and draws once a picture; here the steps have a fixed rate, the camera shows a turn one step after it was read
// (CameraMain::PreUpdate takes the angles before the step's own are added), and a picture between two steps shows the
// time before the newer one: up to a tenth of a second. So each picture that is shown moves the world under the camera
// by what the mouse has turned it since: what the finished steps have not shown yet, and what came from the device since
// the last one. Drawing only: the next step takes the same motion to the same angles.
//
// The cursor on the ground and the aim are the mouse's as well: the original puts them where it is before each picture.
// The steps do it 30 times a second, and what they draw is shown over the step after; so a picture puts their meshes
// where the mouse has them by then (Device::SetHand).
#include "fswth/fwd.h"

namespace fsw::gpu {
struct Hand;
}

namespace fswth::late_camera {

// The mouse turned the camera in this step
void Turned(float azimuth, float inclination);
// Before the step's camera is placed: the angles it can be turned further until it is shown (radians, for the culling)
void GetMargin(float &pan, float &tilt);
// After the step's camera is placed
void EndStep();
// For a picture `fraction` of the way to the last step's: how the world moves (Device::SetLate). False: it stays
bool GetMotion(float fraction, float moved[12]);

// The step's cursor lies on the ground here (after EndStep). It goes with the pointer if it lies under it; where it may not
// go or a wall has pushed it aside it comes to this place during the step, from where the last picture had it
void HoldCursor(const ZeroVector3 &place, const ZeroVector3 &normal);
// While it lives the cursor's meshes are drawn
class HeldCursor {
public:
    HeldCursor();
    ~HeldCursor();
    HeldCursor(const HeldCursor &) = delete;
    HeldCursor &operator=(const HeldCursor &) = delete;
};
// For a picture `fraction` of the way to the last step's. False: everything is where the steps have it
bool GetHand(float fraction, fsw::gpu::Hand &hand);

void SetEnabled(bool bOn);
// Beside the device's: counts since the last step (tests, and the hidden program, which has no window)
void SetFresh(int x, int y);

}  // namespace fswth::late_camera
