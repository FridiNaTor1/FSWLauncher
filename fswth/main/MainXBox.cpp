#include "fswth/main/MainXBox.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/main/CApplicationManager.h"
#include "fswth/main/InitHandler.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/main/Settings.h"
#include "fswth/main/SplashScreen.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/xbox_types.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/utility/OS.h"

namespace fswth {

char g_defaultLevel[10] = "Shell.pak";

// The level to start in place of the shell
bool ReadCommandINI() {
    char name[128], text[0x400];
    std::snprintf(name, sizeof name, "%sAddon\\command.ini", g_DataPath);
    ZeroFile file(name, "rt");
    if (!file)
        return false;
    text[0] = 0;
    file.Gets(text, sizeof text);
    if (!std::isprint(static_cast<unsigned char>(text[0])))
        return false;
    CSettings::Get().SetCommandLineLevel(text);
    return true;
}

int main() {
    std::srand(static_cast<unsigned int>(ZeroTime::GetCounter()));
    ApplicationInit();
    if (!ReadCommandINI() && g_LaunchDataType == 3 && g_LaunchData.Data[0])
        CSettings::Get().SetCommandLineLevel(reinterpret_cast<const char *>(g_LaunchData.Data));
    CSettings::Get().LoadShell();
    CApplicationManager &manager = CApplicationManager::Get();
    manager.Init();
    manager.ContextSwitch("Shell");
    // The picture is a section of the disc's program (region 1: "fswcopyright_us"); the installer writes it out.
    std::vector<unsigned char> picture;
    if (files::Read(files::Exists("D:\\us.sku") ? "D:\\fswcopyright_us.tga" : "D:\\fswcopyright.tga", picture)) {
        SplashScreen::Display(picture.data());
        g_LegalScreenTime = static_cast<int>(ZeroTime::GetRealTimeMs());
    }
    while (frame::Begin() && manager.Run()) {
    }
    MissionHandler::Get().FinishPicture();
    return 0;
}

}  // namespace fswth
