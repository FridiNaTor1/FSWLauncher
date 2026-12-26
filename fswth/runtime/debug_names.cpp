#include "fswth/runtime/debug_names.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

#include "engine/platform/log.h"
#include "fswth/import/wld.h"
#include "fswth/import/world.h"
#include "fswth/runtime/files.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth::debug_names {

static std::unordered_map<unsigned int, std::string> &Names() {
    static std::unordered_map<unsigned int, std::string> s_Names;
    return s_Names;
}

void Learn(std::string_view name) {
    if (name.empty() || name.size() > 100)
        return;
    std::string text(name);
    const unsigned int crc = CalcLowerCRC(text.c_str());
    Names().try_emplace(crc, std::move(text));
}

void LearnLevel(const char *pPakFile) {
    static std::string s_Last;
    if (!pPakFile || s_Last == pPakFile)
        return;
    s_Last = pPakFile;
    std::vector<unsigned char> file;
    import::WldPak pak;
    std::string error = "no such file";
    if (!files::Read(pPakFile, file) || !pak.load(file, &error)) {
        fsw::log::print("debug menu: no names from %s: %s", pPakFile, error.c_str());
        return;
    }
    // first the behaviours, which have capital letters
    for (const auto &temp : pak.tempFiles()) {
        import::World world;
        if (temp.data.size() <= 4 || temp.data[0] != import::World::kVersion || !world.read(temp.data))
            continue;
        for (const import::WorldChunk &chunk : world.chunks) {
            if (chunk.tag != import::WorldTag("BEHV"))
                continue;
            std::string word;
            for (const uint8_t c : chunk.data) {
                if (std::isalnum(c) || c == '_') {
                    word += static_cast<char>(c);
                    continue;
                }
                Learn(word);
                word.clear();
            }
            Learn(word);
        }
        for (const std::string_view name : world.names)
            Learn(name);
    }
    for (const std::string_view name : pak.names())
        Learn(name);
}

const char *Text(CRC name) {
    if (!name.crc)
        return "-";
    if (const auto it = Names().find(name.crc); it != Names().end())
        return it->second.c_str();
    // apart from the names, because a later level may know it
    static std::unordered_map<unsigned int, std::string> s_Numbers;
    std::string &text = s_Numbers[name.crc];
    if (text.empty()) {
        char number[16];
        std::snprintf(number, sizeof number, "#%08x", name.crc);
        text = number;
    }
    return text.c_str();
}

const char *Text(CCore *pCore) {
    return pCore ? Text(pCore->_cCoreName) : "-";
}

CRC Value(const char *pText) {
    if (!pText || !pText[0] || (pText[0] == '-' && !pText[1]))
        return CRC(0);
    if (pText[0] == '#')
        return CRC(static_cast<int>(std::strtoul(pText + 1, nullptr, 16)));
    return CRC(pText);
}

}  // namespace fswth::debug_names
