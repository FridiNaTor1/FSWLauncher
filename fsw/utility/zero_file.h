#pragma once
// ZeroFile's memory files (C:/FSW/LIBRARIES/SOURCE/ZERO/PS2/ZeroFile.cpp, SLES_531.14), ported:
//   ZeroFile::AddMemFiles 0x421338    a level's MemFileSystem tables (WldHeader +0x194 / +0x198) join a list; the
//                                     newest table is searched first
//   ZeroFile::DelMemFiles             the level's tables leave the list (FreeLevel)
//   MemFileSystem::Find 0x420c18      {int count; {u32 CalcLowerCRC(name), u32 size, data*}[count]}
//   ZeroFile::ZeroFile 0x420db0 / OpenFile: a name without a path separator is looked up in the memory files first
//   ZeroFile::Gets 0x421f78           reads up to n - 1 characters or to a '\n'; the '\n' itself is overwritten by
//                                     the terminating NUL (a "\r\n" line keeps its '\r'); at the end of the file it
//                                     returns null, also when it read characters before the end
//   ZeroFile::Getc, Tell, SeekCur, Size
//   ZeroFile::FindToken 0x4221a8      text files: from the current position, Scanf("%[^\t\r\n= ]") a word, compare it
//                                     (strcasecmp) with the token, else SeekCur(1) and scan again, until Eof. A token
//                                     not found leaves the position at the end (no seek back), so every later
//                                     ReadToken of the same file fails too (camera.ini's "_CutDist" is not in the file)
//   ZeroFile::ReadToken 0x422278      FindToken, then Scan(format) from there: -1 when the token is not found
//   ZeroFile::ReadSectionToken 0x422310  Rewind, FindToken(section), FindToken(token), then Scan(format): 0 when
//                                     the section or the token is not found (ai.ini, ui.ini)
// The port keeps the tables as views into the loaded level (fsw/main/level.h). Disc files through ZeroFile (the
// original's fallback when no memory file matches) are not needed by the ported code: Open fails for them.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

struct MemFileEntry {
    uint32_t crc = 0;
    const uint8_t* data = nullptr;
    size_t size = 0;
};

class ZeroFile {
public:
    // A memory-file table (one MemFileSystem); `tag` identifies the owner for DelMemFiles.
    static void AddMemFiles(std::vector<MemFileEntry> table, const void* tag);
    static void DelMemFiles(const void* tag);
    static void ResetMemFiles();  // tests
    // Diagnostic snapshot in lookup order. Payloads remain owned by the loaded level.
    static std::vector<MemFileEntry> MemoryFiles();
    static const MemFileEntry* FindMemFile(const char* name);

    ZeroFile(const char* name, const char* mode);
    bool IsOpen() const { return m_data != nullptr; }
    int Getc();
    char* Gets(char* dst, int n);
    long Tell() const { return long(m_pos); }
    void SeekCur(long delta);
    size_t Size() const { return m_size; }
    const uint8_t* Data() const { return m_data; }
    bool Eof() const { return m_pos >= m_size; }
    bool FindToken(const char* token);
    // ReadToken with a scanf format (" = %f, %f"); the number of fields read, -1 when the token is not found
    template <typename... T>
    int ReadToken(const char* token, const char* format, T*... out) {
        if (!FindToken(token)) return -1;
        return Scan(format, out...);
    }

    void Rewind() { m_pos = 0; }
    template <typename... T>
    int ReadSectionToken(const char* section, const char* token, const char* format, T*... out) {
        Rewind();
        if (!FindToken(section) || !FindToken(token)) return 0;
        return Scan(format, out...);
    }

private:
    template <typename... T>
    int Scan(const char* format, T*... out) {
        const std::string rest(reinterpret_cast<const char*>(m_data) + m_pos, m_size - m_pos);
        const std::string f = std::string(format) + "%n";
        int used = 0;
        const int n = std::sscanf(rest.c_str(), f.c_str(), out..., &used);
        m_pos += size_t(used);
        return n;
    }
    const uint8_t* m_data = nullptr;
    size_t m_size = 0, m_pos = 0;
};
