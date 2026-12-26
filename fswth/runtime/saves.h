#pragma once
// The saved games of the Xbox: each has a name of its own and is a folder of U:\ with files in it. The folder's name is
// the saved game's, with everything a file system may refuse written as %XXXX.
#include <filesystem>
#include <string>
#include <vector>

#include "fswth/fwd.h"

namespace fswth::saves {

// "U:\...\" with the end mark; the folder comes with the first file written
std::string Folder(const wchar *name);
// `pWhole`: false if the folder couldn't be read to its end, so that there may be more
std::vector<std::u16string> List(bool *pWhole = nullptr);
bool Delete(const wchar *name);
// Gives it a name that List() doesn't know: NAME.damaged, NAME.damaged2 and so on. The folder it is now; empty: nothing was moved
std::filesystem::path SetAside(const wchar *name, const char *why);
// Where the folder is or would be, once all is written
std::filesystem::path Path(const wchar *name);

}  // namespace fswth::saves
