#pragma once
// Bolt3d's trigonometry (C:/FSW/Bolt3d/Bolt3d/Node.cpp group) and the VU0 micro subroutine Vu0_SinCos, as the
// animation code calls them.
//   MMI::Trig_Asin 0x3ca700 / Trig_Acos 0x3ca7a8: FUN_003ca6b8 = x + x (c0 x^2 + c1 x^4 + c2 x^6 + c3 x^8), constants
//     0x500b28 {1/6, 0.075, 0.0446428582, 0.0303819440} (the arcsine series), directly for |x| <= 0.70710677
//     (gp-0x5f9c), else through sqrt(1 - x^2); the sign / quadrant fixed up afterwards.
//   Vu0_SinCos (VU0 micro 0xd88, `vcallms 0x1b1`): vf1.x = sin a, vf1.y = cos a by the odd polynomial
//     6.28319 x - 41.3417 x^3 + 81.6022 x^5 - 76.575 x^7 + 39.7107 x^9 = sin(2 pi x) on x = |frac(t / 2 pi) - 0.5|
//     - 0.25, t = |a - pi/2| (sine) / |a| (cosine); frac by the 1.5 * 2^23 rounding trick (VU0 rounds towards zero,
//     so it is t / 2 pi - floor(t / 2 pi)).
namespace MMI {

float TrigAsin(float x);
float TrigAcos(float x);
void Vu0SinCos(float a, float* s, float* c);

}  // namespace MMI
