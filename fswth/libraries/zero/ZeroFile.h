#pragma once
#include <cstdarg>
#include <cstdio>
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

// The files packed into a level, by the lower-case CRC of their names. Was the pak's own table in place; the pak
// loader (main/LoadPAK) fills it.
class MemFileSystem {
public:
    struct FileEntry {
        CRC name;
        int size;
        char *data;
    };

    const MemFileSystem::FileEntry *Find(CRC name) const;
    void Delete(CRC name);
    void Flush();

    std::vector<FileEntry> _Entries;
};

class ZeroExtFile {
public:
    virtual ~ZeroExtFile() = default;
    virtual void Release() { delete this; }
    virtual int GetSize() = 0;
    virtual int Tell() = 0;
    virtual int Seek(int) = 0;
    virtual int Read(char *, int) = 0;
};

class ZeroFile {
public:
    ZeroFile(const ZeroFile &) = delete;
    ZeroFile(const MemFileSystem::FileEntry *file);
    ZeroFile(CRC, const char *);
    ZeroFile(const char *Name, const char *type);
    ZeroFile();
    virtual ~ZeroFile();
    operator int() const;
    static bool SearchFile(const char *name, const char *path, char *fullPathName);
    static void AddMemFiles(MemFileSystem *files);
    static void DelMemFiles(MemFileSystem *files);
    int Eof() const;
    int SkipWhite() const;
    int SeekSet(int offset) const;
    int SeekCur(int offset) const;
    int SeekEnd(int offset) const;
    int Tell() const;
    int Size() const;
    int Scanf(const char *format, ...) const;
    int Print(const char *format, ...) const;
    int ReadToken(const char *Token, const char *format, ...) const;
    int ReadSectionToken(const char *section, const char *token, const char *format, ...) const;
    int Read8(void *const buffer, int size, int count) const;
    int Read16(void *const buffer, int size, int count) const;
    int Read32(void *const buffer, int size, int count) const;
    int Read(void *const buffer, int size, int count) const;
    int Write(const void *buffer, int size, int count) const;
    int FindToken(const char *Token) const;
    char *Gets(char *string, int n) const;
    int Getc() const;
    int Putc(int ch) const;
    int Ungetc(int ch) const;
    int Flush() const;
    void Rewind() const;
    char *GetBuffer() const;
    void CloseFile();
    void OpenFile(CRC, int);
    void OpenFile(const char *name, const char *type);
    int CalcFlags(const char *type);
    void ReadExtFile();
    int Vscanf(const char *format, va_list arglist) const;
    int Inc() const;
    int UnInc(int ch) const;
    int Scan(const char *format, va_list arglist) const;
    int BinScan(const char *format, va_list arglist) const;
    int BinFindToken(const char *token) const;
    char *BinGets(char *string, int n) const;
    ZeroFile &operator=(const ZeroFile &) = delete;

    std::FILE *handle;  // a file being written; reading goes through extFile
    char *bufBase;
    char *bufAlloc;
    int bufSize;
    char *bufPtr;
    bool isBinary;
    ZeroExtFile *extFile;
};

class MemFile : public ZeroExtFile {
public:
    MemFile(const MemFile &) = default;
    MemFile(char *buffer, int size) : bufBase(buffer), bufSize(size), bufPtr(buffer) {}
    virtual int GetSize() override { return bufSize; }
    virtual int Tell() override;
    virtual int Seek(int offset) override;
    virtual int Read(char *buffer, int size) override;
    MemFile &operator=(const MemFile &) = default;

    char *bufBase;
    int bufSize;
    char *bufPtr;
};

}  // namespace fswth
