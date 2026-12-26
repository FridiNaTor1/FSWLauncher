#pragma once
// Adapted from SafeHouse (platform/settings_ini.h, MIT, same author).
// A small INI document for the settings files (launcher/launcher_settings.h): sections, "key = value" lines,
// whole-line comments (";" or "#"), case-insensitive section and key lookup, the order of the file kept. Reading never
// fails: a line that is not a section, a key or a comment is skipped. Text is UTF-8 (a BOM is skipped); line ends are
// LF or CRLF. Writing goes through a temporary file and an atomic replace (whole_file.h).
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>
#include "whole_file.h"

namespace fsw::ini {
namespace fs = std::filesystem;

inline std::string trim(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}
inline std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return out;
}
inline bool equalNoCase(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}
// A key's canonical form for lookups: lower case, without spaces, "_" or "-" ("Invert Turret" == "invert_turret").
inline std::string keyForm(std::string_view s) {
    std::string out;
    for (char c : s)
        if (!std::isspace(static_cast<unsigned char>(c)) && c != '_' && c != '-') out += char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

struct Entry {
    std::string key, value;
};
struct Section {
    std::string name;
    std::vector<Entry> entries;
};

struct Document {
    std::vector<Section> sections; // the entries before the first header are in a section named ""

    Section* section(std::string_view name) {
        for (auto& s : sections)
            if (keyForm(s.name) == keyForm(name)) return &s;
        return nullptr;
    }
    const Section* section(std::string_view name) const { return const_cast<Document*>(this)->section(name); }
    // The value of a key (the last one when the file repeats it), or null.
    const std::string* find(std::string_view sectionName, std::string_view key) const {
        const Section* s = section(sectionName);
        if (!s) return nullptr;
        const std::string form = keyForm(key);
        for (auto it = s->entries.rbegin(); it != s->entries.rend(); ++it)
            if (keyForm(it->key) == form) return &it->value;
        return nullptr;
    }
    void set(std::string_view sectionName, std::string_view key, std::string value) {
        Section* s = section(sectionName);
        if (!s) {
            sections.push_back({ std::string(sectionName), {} });
            s = &sections.back();
        }
        const std::string form = keyForm(key);
        for (auto& e : s->entries)
            if (keyForm(e.key) == form) {
                e.value = std::move(value);
                return;
            }
        s->entries.push_back({ std::string(key), std::move(value) });
    }
    // Removes every entry of a key (a setting that no longer exists).
    void erase(std::string_view sectionName, std::string_view key) {
        Section* s = section(sectionName);
        if (!s) return;
        const std::string form = keyForm(key);
        std::erase_if(s->entries, [&](const auto& e) { return keyForm(e.key) == form; });
    }
};

inline size_t trailingComment(std::string_view value) {
    for (size_t i = 1; i < value.size(); ++i)
        if ((value[i] == ';' || value[i] == '#') && std::isspace(static_cast<unsigned char>(value[i - 1]))) return i;
    return std::string_view::npos;
}

// Parses INI text. A value keeps everything after the first "=", trimmed; a trailing comment needs whitespace before
// its ";" or "#" ("Jump = Space ; the default"). Quotes around a value are removed.
inline Document parse(std::string_view text) {
    Document doc;
    doc.sections.push_back({ "", {} });
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF)
        text.remove_prefix(3);
    size_t pos = 0, current = 0;
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) end = text.size();
        std::string line = trim(text.substr(pos, end - pos));
        pos = end + 1;
        if (line.empty() || line[0] == ';' || line[0] == '#') {
            if (end == text.size()) break;
            continue;
        }
        if (line.front() == '[') {
            const size_t close = line.find(']');
            if (close != std::string::npos) {
                // (a repeated header continues its section)
                const std::string name = trim(std::string_view(line).substr(1, close - 1));
                if (!doc.section(name)) doc.sections.push_back({ name, {} });
                current = size_t(doc.section(name) - doc.sections.data());
            }
            if (end == text.size()) break;
            continue;
        }
        const size_t eq = line.find('=');
        if (eq != std::string::npos && eq > 0) {
            std::string key = trim(std::string_view(line).substr(0, eq));
            std::string value = trim(std::string_view(line).substr(eq + 1));
            // (a quoted value is kept whole, a " ;" / " #" inside it included (an audio device's name); a comment may
            //  follow the closing quote)
            const size_t close = value.size() >= 2 && value.front() == '"' ? value.find('"', 1) : std::string::npos;
            if (close != std::string::npos &&
                (close + 1 == value.size() || std::isspace(static_cast<unsigned char>(value[close + 1]))))
                value = value.substr(0, close + 1);
            else if (const auto comment = trailingComment(value); comment != std::string_view::npos)
                value = trim(std::string_view(value).substr(0, comment));
            if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
            if (!key.empty()) doc.sections[current].entries.push_back({ std::move(key), std::move(value) });
        }
        if (end == text.size()) break;
    }
    return doc;
}

// Builds a commented INI file in order.
class Writer {
public:
    void comment(std::string_view text) {
        // (multi-line comments: one "; " per line)
        size_t pos = 0;
        while (true) {
            const size_t end = text.find('\n', pos);
            const std::string_view line = text.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos);
            m_out << (line.empty() ? ";" : "; ") << line << '\n';
            m_any = true;
            if (end == std::string_view::npos) break;
            pos = end + 1;
        }
    }
    void blank() { m_out << '\n'; }
    void section(std::string_view name) {
        if (m_any) m_out << '\n';
        m_out << '[' << name << "]\n";
        m_any = true;
    }
    void value(std::string_view key, std::string_view value) { m_out << key << " = " << value << '\n'; m_any = true; }
    std::string str() const { return m_out.str(); }

private:
    std::ostringstream m_out;
    bool m_any = false;
};

// A document's sections in order as INI text (keys this version does not know are kept), `header` as the first
// comment.
inline std::string serialize(const Document& doc, std::string_view header) {
    Writer w;
    if (!header.empty()) w.comment(header);
    for (const Section& s : doc.sections) {
        if (s.name.empty() && s.entries.empty()) continue;
        if (!s.name.empty()) w.section(s.name);
        for (const Entry& e : s.entries) {
            // parse removes quotes. Protect a literal comment marker on
            // every rewrite, including when the launcher edits another key.
            if (trailingComment(e.value) != std::string_view::npos && e.value.find('"') == std::string::npos)
                w.value(e.key, "\"" + e.value + "\"");
            else w.value(e.key, e.value);
        }
    }
    return w.str();
}

// (who writes the file again asks readWholeFile, or uses save below: one that can't be read now isn't an empty one)
inline bool readFile(const fs::path& file, std::string& out) { return readWholeFile(file, out) == FileRead::Whole; }

// Whole or not at all (whole_file.h). Creates the parent folder.
inline bool writeFileAtomic(const fs::path& file, std::string_view text) {
    std::error_code ec;
    if (file.has_parent_path()) fs::create_directories(file.parent_path(), ec);
    if (ec) return false;
    return writeWholeFile(file, text.data(), text.size());
}

// For a program whose settings file was there at the start and couldn't be read, so that it runs with the standard values:
// what it would have written of them. What differs from that later is the player's. Else empty.
using Unread = std::optional<Document>;

// Writes a program's settings file again: what `fill` puts into its document, the rest as it stands there. False: nothing
// was written, since the file can't be read now or can't be written. After an unread start only the player's changes go in.
template <class Fill>
bool save(const fs::path& file, Unread& unread, const Fill& fill, std::string_view header) {
    std::string text;
    const FileRead read = readWholeFile(file, text);
    if (read == FileRead::Failed) return false;
    Document doc = parse(text);
    if (!unread || read == FileRead::Missing) {
        fill(doc);
        if (!writeFileAtomic(file, serialize(doc, header))) return false;
        unread.reset();
        return true;
    }
    Document now;
    fill(now);
    bool changed = false;
    for (const Section& s : now.sections)
        for (const Entry& e : s.entries)
            if (const std::string* before = unread->find(s.name, e.key); !before || *before != e.value) {
                doc.set(s.name, e.key, e.value);
                changed = true;
            }
    if (changed && !writeFileAtomic(file, serialize(doc, header))) return false;
    unread = std::move(now);
    return true;
}
} // namespace fsw::ini
