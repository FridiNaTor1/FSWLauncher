// Include after Windows headers. These Win32 aliases also name native UI and renderer methods.
#undef DrawText
#undef PlaySound
#undef LoadImage
#undef MessageBox
#undef DrawState
// Ordinary names of variables here; other Windows headers want the capital ones, which stand for these.
#undef near
#undef far
#undef NEAR
#undef FAR
#define NEAR
#define FAR
