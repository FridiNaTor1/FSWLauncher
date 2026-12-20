#include "main/dllreg.h"

#include <cctype>
#include <cstring>

#include "mmi/system.h"
#include "script/chapter1.h"
#include "script/chapter2.h"
#include "script/chapter3.h"
#include "script/chapter4.h"
#include "script/chapter5.h"
#include "script/chapter6.h"
#include "script/training.h"

namespace {
NativeModule* sLoaded = nullptr;  // gDllBuff's module

std::string Lower(const char* s) {
    std::string out;
    for (; *s; ++s) out += char(std::tolower(static_cast<unsigned char>(*s)));
    return out;
}
}  // namespace

std::vector<NativeModule>& NativeModules() {
    // Module paths from each DLL's header (+0x14); the contents (ctors) are ported with the levels.
    static std::vector<NativeModule> modules = {
        {"shell.rel", "c:\\fsw\\fsw\\ps2\\Shell\\PS2_EE_DVD_EFIGS\\Shell.elf", true, {}, {}},
        {"training.rel", "Training.elf", false, {fsw::script::TrainingModuleRegister}, {fsw::script::TrainingModuleUnregister}},
        {"chapter1.rel", "Chapter1.elf", false, {fsw::script::Chapter1Register}, {fsw::script::Chapter1Unregister}},
        {"chapter2.rel", "Chapter2.elf", false, {fsw::script::Chapter2Register}, {fsw::script::Chapter2Unregister}},
        {"chapter3.rel", "Chapter3.elf", false, {fsw::script::Chapter3Register}, {fsw::script::Chapter3Unregister}},
        {"chapter4.rel", "Chapter4.elf", false, {fsw::script::Chapter4Register}, {fsw::script::Chapter4Unregister}},
        {"chapter5.rel", "Chapter5.elf", false, {fsw::script::Chapter5Register}, {fsw::script::Chapter5Unregister}},
        {"chapter6.rel", "Chapter6.elf", false, {fsw::script::Chapter6Register}, {fsw::script::Chapter6Unregister}},
    };
    return modules;
}

NativeModule* FindNativeModule(const char* path) {
    const char* base = path;
    for (const char* p = path; *p; ++p)
        if (*p == '/' || *p == '\\') base = p + 1;
    const std::string name = Lower(base);
    for (NativeModule& m : NativeModules())
        if (name == m.dllName) return &m;
    return nullptr;
}

DllLoad LoadChapterDLL(const char* path) {
    NativeModule* m = FindNativeModule(path);
    if (!m) {
        MMI::BootLog("LoadChapterDLL(%s): no native module of that name", path);
        return DllLoad::Unknown;
    }
    if (m->cut) {
        MMI::BootLog("LoadChapterDLL(%s): cut (DNAS module), not loaded", path);
        return DllLoad::Cut;
    }
    FreeChapterDLL();
    for (auto ctor : m->ctors) ctor();
    sLoaded = m;
    MMI::BootLog("LoadChapterDLL(%s): native module %s, %zu constructors", path, m->moduleName, m->ctors.size());
    return DllLoad::Loaded;
}

void FreeChapterDLL() {
    if (!sLoaded) return;
    for (auto it = sLoaded->dtors.rbegin(); it != sLoaded->dtors.rend(); ++it) (*it)();
    sLoaded = nullptr;
}

const NativeModule* LoadedChapterDLL() { return sLoaded; }
