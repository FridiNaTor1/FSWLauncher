#pragma once
// Extract -> edit -> rebuild (notes/ASSETS.md sections 4 and 5): the game's assets as editable files, and the edited
// files back into the install's override packages (assets/overrides.fswi), which the importers ask before they
// decode an original asset (engine/assets/overrides.h).
//
//   fsw --extract-assets <folder> --data <install> [--kinds textures,sounds,text,config,files]
//   fsw --rebuild-assets <folder> [<folder>...] --data <install>
//   fsw --asset-inventory <out.tsv> --data <install>    (developers: the release inventory, notes/ASSETS.md section 8)
//
// The runtime binary carries the tool because it has every importer; the launcher starts it (`--extract-assets`,
// `--rebuild-assets`, the Assets buttons). Extracting reads the original assets (overrides off); rebuilding reads
// only the folders (`extracted.tsv` says what each file replaces) and writes the overrides of every file that differs
// from what was extracted, plus every file added under `files/`. Later folders win (mods over an edit).
// Languages (notes/ASSETS.md section 9): `languages/<Folder>/` holds a language package as editable files:
// language.ini (name, code, locale, fallback), text.txt (the table as text), movies/<NAME> (a movie of its own, e.g.
// ATTRACT1.PSS) and speech/<the sounds/ path of an extracted sound>.wav or speech/<64-hex key>.wav (that sound,
// spoken in this language). A changed or new folder is rebuilt into the override build as the language's own package
// (override-lang-<folder>.fswp): the game lists it, a new code is a new language. A folder with only languages/ needs
// no extracted.tsv.
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace fsw::modding {

struct ExtractOptions {
    bool textures = true, sounds = true, text = true, config = true;
    bool files = false;  // every logical file as it is (large: the whole game)
    bool languages = true;  // each language package: languages/<Folder>/language.ini + text.txt
};
struct ToolResult {
    bool ok = false;
    std::string message;
    size_t written = 0, skipped = 0, failed = 0;
};
using ToolLog = std::function<void(const std::string&)>;

ToolResult ExtractAssets(const std::filesystem::path& install, const std::filesystem::path& folder,
                         const ExtractOptions& options, const ToolLog& log);
ToolResult RebuildAssets(const std::vector<std::filesystem::path>& folders, const std::filesystem::path& install,
                         const ToolLog& log);

// The text form of a .lng table and back (one entry per line: "0x<key>\t<text>", \n \r \t \\ escaped; a key
// without a tab has no string; a first line "#lng <searchCount>").
bool LngToText(const std::vector<uint8_t>& lng, std::string* text);
bool TextToLng(const std::string& text, std::vector<uint8_t>* lng, std::string* error);

// `fsw --extract-assets ...` / `--rebuild-assets ...`: the exit code, or -1 when argv is not a tool command.
int RunAssetTool(int argc, char** argv);

}  // namespace fsw::modding
