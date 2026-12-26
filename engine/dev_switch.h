#pragma once
// The switches for development and tests: environment variables FSW_DEV_*, tools/routes/playthrough.py uses them to play the
// campaign. A published program (FSW_RELEASE_BUILD) links dev_switch_off.cpp, in which every one of them is unset whatever
// the environment says; notes/RELEASING.md tells which variables work there.
namespace fsw {
// The variable's value, or null.
const char* DevSwitch(const char* name);
// Whether this program has them at all.
bool DevSwitches();
// Whether this program makes the choices of a phone or a standalone headset: on Android always, on a computer with FSW_DEV_QUEST set
// (notes/VR.md, "A computer's run as the Quest").
inline bool Handheld() {
#ifdef __ANDROID__
    return true;
#else
    static const bool like = DevSwitch("FSW_DEV_QUEST") != nullptr;
    return like;
#endif
}
}  // namespace fsw
