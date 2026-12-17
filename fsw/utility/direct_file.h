#pragma once
// CDirectFile (C:/FSW/FSW, `[inferred] after Objects/CLODObject.cpp`, SLES_531.14 0x1597b8-0x159b60): a whole file
// read through MMI::MMIFILE (0x8000-byte buffer). The constructor turns the game's Windows-style path into the
// disc's 8.3 name (CDirectFilePath, main/location.h): "d:\Language\Text_English.lng" -> "Language\Text_Eng.lng"
// (MMI::MakePlatformFilePath then finds LANGUAGE/TEXT_ENG.LNG).
//   CDirectFile::CDirectFile(char const *, bool open, bool, bool) 0x1597b8, ~CDirectFile 0x159928, Close 0x159970,
//   GetSize 0x1599c0, Read 0x159a00. (Write / WriteAsync / WaitAsync are empty in this build.)
#include <cstdint>
#include <memory>
#include <string>

#include "bolt/mmifile.h"

class CDirectFile {
public:
    explicit CDirectFile(const char* path, bool open = true);
    ~CDirectFile();
    CDirectFile(const CDirectFile&) = delete;
    CDirectFile& operator=(const CDirectFile&) = delete;
    bool IsOpen() const { return m_file != nullptr; }
    void Close();
    long GetSize() const;
    long Read(void* dst, uint32_t size);

private:
    std::unique_ptr<MMI::MMIFILE> m_file;
};
