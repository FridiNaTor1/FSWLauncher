#include "fswth/libraries/zero/ZeroFile.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

#include "engine/platform/fs_util.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/strings.h"

namespace fswth {

static ZeroList<MemFileSystem *> memFiles;

const MemFileSystem::FileEntry *MemFileSystem::Find(CRC name) const {
    for (const FileEntry &entry : _Entries)
        if (entry.name == name)
            return &entry;
    return nullptr;
}

void MemFileSystem::Delete(CRC name) {
    for (FileEntry &entry : _Entries)
        if (entry.name == name)
            entry.name = 0;
}

void MemFileSystem::Flush() {
    std::erase_if(_Entries, [](const FileEntry &entry) { return entry.name == 0; });
}

int MemFile::Tell() {
    return static_cast<int>(bufPtr - bufBase);
}

int MemFile::Seek(int offset) {
    bufPtr += offset;
    return static_cast<int>(bufPtr - bufBase);
}

int MemFile::Read(char *buffer, int size) {
    const int left = bufSize - Tell();
    if (size > left)
        size = left;
    if (size <= 0)
        return 0;
    std::memcpy(buffer, bufPtr, size);
    bufPtr += size;
    return size;
}

ZeroFile::ZeroFile() :
    handle(nullptr), bufBase(nullptr), bufAlloc(nullptr), bufSize(0), bufPtr(nullptr), isBinary(false),
    extFile(nullptr) {}

ZeroFile::ZeroFile(const char *Name, const char *type) : ZeroFile() {
    OpenFile(Name, type);
}

ZeroFile::ZeroFile(CRC Name, const char *type) : ZeroFile() {
    OpenFile(Name, CalcFlags(type));
}

ZeroFile::ZeroFile(const MemFileSystem::FileEntry *file) : ZeroFile() {
    if (file) {
        bufBase = bufPtr = file->data;
        extFile = new MemFile(file->data, file->size);
    }
}

ZeroFile::~ZeroFile() {
    CloseFile();
}

// Names without a folder are files of the loaded level; the others are on the disc or the user's folder.
void ZeroFile::OpenFile(const char *name, const char *type) {
    extFile = nullptr;
    const int flags = CalcFlags(type);
    if (!flags && !std::strchr(name, '\\') && !std::strchr(name, '/')) {
        OpenFile(CRC(name), flags);
        return;
    }
    if (flags) {
        const std::filesystem::path path = files::Resolve(name);
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
#ifdef _WIN32
        handle = _wfopen(path.c_str(), flags == 2 ? L"ab" : L"wb");
#else
        handle = std::fopen(path.c_str(), flags == 2 ? "ab" : "wb");
#endif
        return;
    }
    if ((*name == 'D' || *name == 'd') && name[1] == ':')
        name += 2;
    while (*name == '.' || *name == '\\' || *name == '/')
        name++;
    std::vector<unsigned char> data;
    if (!files::Read(name, data) || data.empty())
        return;
    bufSize = static_cast<int>(data.size());
    bufAlloc = new char[bufSize + 1];
    std::memcpy(bufAlloc, data.data(), bufSize);
    bufAlloc[bufSize] = '\0';
    bufBase = bufPtr = bufAlloc;
    ReadExtFile();
}

void ZeroFile::OpenFile(CRC namecrc, int oflag) {
    if (oflag)
        return;
    for (auto *node = memFiles.GetFirst(); node; node = node->next)
        if (const MemFileSystem::FileEntry *entry = node->info->Find(namecrc)) {
            bufBase = bufPtr = entry->data;
            extFile = new MemFile(entry->data, entry->size);
            return;
        }
}

// 0 to read, 1 to write a new file, 2 to append
int ZeroFile::CalcFlags(const char *type) {
    int flags = 0;
    for (; *type; type++) {
        if (*type == 'w')
            flags = 1;
        else if (*type == 'a')
            flags = 2;
    }
    return flags;
}

void ZeroFile::ReadExtFile() {
    isBinary = static_cast<signed char>(*bufBase) < 6;
    extFile = new MemFile(bufBase, bufSize);
}

void ZeroFile::CloseFile() {
    if (handle)
        std::fclose(handle);
    handle = nullptr;
    if (extFile)
        extFile->Release();
    extFile = nullptr;
    if (bufAlloc) {
        delete[] bufAlloc;
        bufAlloc = nullptr;
        bufSize = 0;
        bufBase = nullptr;
        bufPtr = nullptr;
    }
}

void ZeroFile::AddMemFiles(MemFileSystem *files) {
    memFiles.Append(files);
}

void ZeroFile::DelMemFiles(MemFileSystem *files) {
    for (auto *node = memFiles.GetFirst(); node; node = node->next)
        if (node->info == files) {
            memFiles.Remove(node);
            return;
        }
}

// Looks for a file whose name starts with 'name' in a folder and the folders below it, never on the disc.
bool ZeroFile::SearchFile(const char *name, const char *path, char *fullPathName) {
    if (*path == 'D' || *path == 'd')
        return false;
    std::error_code ec, status;
    for (std::filesystem::directory_iterator entry(files::Resolve(path), ec), end; !ec && entry != end; entry.increment(ec)) {
        const std::string file = fsw::pathToUtf8(entry->path().filename());
        const std::string full = std::string(path) + "\\" + file;
        if (entry->is_directory(status)) {
            if (SearchFile(name, full.c_str(), fullPathName))
                return true;
        } else if (!str::CompareNoCase(file.c_str(), name, str::Len(name))) {
            std::strcpy(fullPathName, full.c_str());
            return true;
        }
    }
    return false;
}

int ZeroFile::Print(const char *format, ...) const {
    char text[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    return handle ? static_cast<int>(std::fwrite(text, 1, std::strlen(text), handle)) : -1;
}

// The compiled form of a text file: 1 end of line, 2 a [section] name, 3 a token before '=' (CRC, length, text),
// 4 a quoted string (length, text), 5 a number (float).
enum BinToken : char {
    BIN_END, BIN_LINE, BIN_SECTION, BIN_NAME, BIN_STRING, BIN_FLOAT,
};

int ZeroFile::BinScan(const char *format, va_list arglist) const {
    char *&at = const_cast<char *&>(bufPtr);
    int count = 0;
    if (!std::strncmp(format, "%s =", 4)) {
        if (*at == BIN_LINE)
            at++;
        char *text = va_arg(arglist, char *);
        if (*at != BIN_NAME) {
            *text = '\0';
            return 0;
        }
        const int length = static_cast<unsigned char>(at[5]);
        std::memcpy(text, at + 6, length);
        text[length] = '\0';
        at += 6 + length;
        count = 1;
        format += 2;
    }
    if (std::strncmp(format, " = ", 3))
        return count;
    format += 3;
    while (*format) {
        if (!std::strncmp(format, "\"%[^\"]\"", 7)) {
            format += format[7] == ' ' ? 8 : 7;
            if (*at != BIN_STRING)
                return count;
            const int length = static_cast<unsigned char>(at[1]);
            char *text = va_arg(arglist, char *);
            std::memcpy(text, at + 2, length);
            text[length] = '\0';
            at += 2 + length;
            count++;
        } else if (!std::strncmp(format, "%f", 2)) {
            format += format[2] == ' ' ? 3 : 2;
            if (*at != BIN_FLOAT)
                return count;
            std::memcpy(va_arg(arglist, float *), at + 1, 4);
            at += 5;
            count++;
        } else if (*format == '\n') {
            if (*at == BIN_LINE)
                at++;
            format++;
        } else {
            return count;
        }
    }
    return count;
}

int ZeroFile::BinFindToken(const char *token) const {
    std::string name = token;
    if (name[0] == '[')
        name = name.substr(1, name.size() - 2);
    const CRC wanted(name.c_str());
    char *&at = const_cast<char *&>(bufPtr);
    const char *start = at;
    bool wrapped = false;
    while (!wrapped || at != start) {
        uint32_t crc;
        switch (*at) {
            case BIN_END:
                if (wrapped)
                    return 0;
                wrapped = true;
                at = bufBase;
                continue;
            case BIN_LINE:
                at++;
                continue;
            case BIN_SECTION:
                std::memcpy(&crc, at + 1, 4);
                at += 5;
                break;
            case BIN_NAME:
                std::memcpy(&crc, at + 1, 4);
                at += 6 + static_cast<unsigned char>(at[5]);
                break;
            case BIN_STRING:
                at += 2 + static_cast<unsigned char>(at[1]);
                continue;
            case BIN_FLOAT:
                at += 5;
                continue;
            default:
                return 0;
        }
        if (crc == wanted.crc)
            return 1;
    }
    return 0;
}

// The line as text again
char *ZeroFile::BinGets(char *string, int) const {
    char *&at = const_cast<char *&>(bufPtr);
    if (*at != BIN_NAME)
        return nullptr;
    char *out = string;
    const auto text = [&](int length, const char *from) {
        std::memcpy(out, from, length);
        out += length;
    };
    int length = static_cast<unsigned char>(at[5]);
    text(length, at + 6);
    at += 6 + length;
    text(2, " =");
    for (;;) {
        if (*at == BIN_STRING) {
            length = static_cast<unsigned char>(at[1]);
            text(2, " \"");
            text(length, at + 2);
            text(1, "\"");
            at += 2 + length;
        } else if (*at == BIN_FLOAT) {
            float value;
            std::memcpy(&value, at + 1, 4);
            out += std::sprintf(out, " %f", value);
            at += 5;
        } else {
            if (*at == BIN_LINE)
                at++;
            text(2, "\n");
            return string;
        }
    }
}

int ZeroFile::Scan(const char *format, va_list arglist) const {
    return isBinary ? BinScan(format, arglist) : Vscanf(format, arglist);
}

int ZeroFile::Scanf(const char *format, ...) const {
    va_list args;
    va_start(args, format);
    const int count = Scan(format, args);
    va_end(args);
    return count;
}

int ZeroFile::SeekSet(int offset) const {
    return extFile ? extFile->Seek(offset - extFile->Tell()) : handle ? std::fseek(handle, offset, SEEK_SET) : -1;
}

int ZeroFile::SeekCur(int offset) const {
    return extFile ? extFile->Seek(offset) : handle ? std::fseek(handle, offset, SEEK_CUR) : -1;
}

int ZeroFile::SeekEnd(int offset) const {
    return extFile ? extFile->Seek(extFile->GetSize() - offset - extFile->Tell()) :
                     handle ? std::fseek(handle, offset, SEEK_END) : -1;
}

int ZeroFile::Tell() const {
    return extFile ? extFile->Tell() : handle ? static_cast<int>(std::ftell(handle)) : -1;
}

int ZeroFile::Size() const {
    if (extFile)
        return extFile->GetSize();
    if (!handle)
        return -1;
    const long position = std::ftell(handle);
    std::fseek(handle, 0, SEEK_END);
    const long size = std::ftell(handle);
    std::fseek(handle, position, SEEK_SET);
    return static_cast<int>(size);
}

int ZeroFile::Getc() const {
    char c;
    return extFile && extFile->Read(&c, 1) == 1 ? c : -1;
}

int ZeroFile::Ungetc(int ch) const {
    if (!extFile || extFile->Tell() <= 0)
        return -1;
    extFile->Seek(-1);
    return ch;
}

int ZeroFile::Putc(int ch) const {
    return handle && std::fputc(ch, handle) != EOF ? ch & 0xff : -1;
}

int ZeroFile::Eof() const {
    return !extFile || extFile->GetSize() <= extFile->Tell();
}

char *ZeroFile::Gets(char *string, int n) const {
    if (isBinary)
        return BinGets(string, n);
    int length = 0;
    while (length < n - 1) {
        const int c = Getc();
        if (c == -1) {
            string[length] = '\0';
            return nullptr;
        }
        if (c == '\n')
            break;
        string[length++] = static_cast<char>(c);
    }
    string[length] = '\0';
    return string;
}

int ZeroFile::Read(void *const buffer, int size, int count) const {
    return extFile ? extFile->Read(static_cast<char *>(buffer), size * count) / size : 0;
}

int ZeroFile::Read8(void *const buffer, int size, int count) const {
    return Read(buffer, size, count);
}

int ZeroFile::Read16(void *const buffer, int size, int count) const {
    return Read(buffer, size, count);
}

int ZeroFile::Read32(void *const buffer, int size, int count) const {
    return Read(buffer, size, count);
}

int ZeroFile::Write(const void *buffer, int size, int count) const {
    return handle ? static_cast<int>(std::fwrite(buffer, size, count, handle)) : 0;
}

int ZeroFile::Flush() const {
    return handle ? std::fflush(handle) : -1;
}

void ZeroFile::Rewind() const {
    SeekSet(0);
}

int ZeroFile::FindToken(const char *Token) const {
    if (isBinary)
        return BinFindToken(Token);
    char word[512];
    word[0] = '\0';
    Scanf("%[^\t\r\n= ]", word);
    while (!Eof()) {
        if (!str::CompareNoCase(word, Token))
            return 1;
        SeekCur(1);
        word[0] = '\0';
        Scanf("%[^\t\r\n= ]", word);
    }
    return 0;
}

int ZeroFile::ReadToken(const char *Token, const char *format, ...) const {
    if (!FindToken(Token))
        return -1;
    va_list args;
    va_start(args, format);
    const int count = Scan(format, args);
    va_end(args);
    return count;
}

int ZeroFile::ReadSectionToken(const char *section, const char *token, const char *format, ...) const {
    Rewind();
    if (!FindToken(section) || !FindToken(token))
        return 0;
    va_list args;
    va_start(args, format);
    const int count = Scan(format, args);
    va_end(args);
    return count;
}

static int HexToDec(int chr) {
    return std::isdigit(chr) ? chr : (chr & ~0x20) - 7;
}

int ZeroFile::Vscanf(const char *format, va_list arglist) const {
    int count = 0, matched = 0, c = 0;
    for (; *format; format++) {
        if (std::isspace(static_cast<unsigned char>(*format))) {
            UnInc(c = SkipWhite());
            while (std::isspace(static_cast<unsigned char>(format[1])))
                format++;
            continue;
        }
        if (*format != '%') {
            c = Inc();
            if (c != *format) {
                UnInc(c);
                break;
            }
            continue;
        }
        bool skip = false, limited = false;
        int width = 0, size = 0;
        for (format++;; format++) {
            if (std::isdigit(static_cast<unsigned char>(*format))) {
                width = width * 10 + *format - '0';
                limited = true;
            } else if (*format == '*') {
                skip = true;
            } else if (*format == 'h') {
                size--;
            } else if (*format == 'l' || *format == 'L') {
                size++;
            } else {
                break;
            }
        }
        const char type = *format;
        const auto next = [&] { return limited && --width < 0 ? -1 : Inc(); };
        std::string text;
        if (type == 'c' || type == 's' || type == '[') {
            bool set[256] = {}, invert = false;
            if (type == 's') {
                for (unsigned char space : {' ', '\t', '\n', '\v', '\f', '\r'})
                    set[space] = true;
                invert = true;
                UnInc(c = SkipWhite());
            } else if (type == '[') {
                format++;
                if (*format == '^') {
                    invert = true;
                    format++;
                }
                for (bool first = true; *format && (*format != ']' || first); first = false, format++) {
                    if (format[1] == '-' && format[2] && format[2] != ']') {
                        for (int i = static_cast<unsigned char>(*format); i <= static_cast<unsigned char>(format[2]); i++)
                            set[i] = true;
                        format += 2;
                    } else {
                        set[static_cast<unsigned char>(*format)] = true;
                    }
                }
            } else {
                invert = true;
                if (!limited)
                    width = 1;
                limited = true;
            }
            while ((c = next()) != -1) {
                if (set[static_cast<unsigned char>(c)] == invert) {
                    UnInc(c);
                    break;
                }
                text += static_cast<char>(c);
            }
            if (text.empty())
                break;
            if (!skip) {
                char *out = va_arg(arglist, char *);
                std::memcpy(out, text.data(), text.size());
                if (type != 'c')
                    out[text.size()] = '\0';
                count++;
            }
        } else if (std::strchr("diuoxXp", type) || std::strchr("eEfgG", type)) {
            const bool real = std::strchr("eEfgG", type) != nullptr;
            c = SkipWhite();
            const auto take = [&] {
                text += static_cast<char>(c);
                c = next();
            };
            if (limited)
                width--;
            if (c == '-' || c == '+')
                take();
            int digits = 0, value = 0, base = type == 'o' ? 8 : type == 'x' || type == 'X' || type == 'p' ? 16 : 10;
            if (real) {
                for (; c != -1 && std::isdigit(static_cast<unsigned char>(c)); digits++)
                    take();
                if (c == '.')
                    for (take(); c != -1 && std::isdigit(static_cast<unsigned char>(c)); digits++)
                        take();
                if (digits && (c == 'e' || c == 'E')) {
                    take();
                    if (c == '-' || c == '+')
                        take();
                    while (c != -1 && std::isdigit(static_cast<unsigned char>(c)))
                        take();
                }
            } else {
                if (c == '0' && (type == 'i' || base == 16)) {
                    take();
                    digits = 1;
                    if (c == 'x' || c == 'X') {
                        take();
                        base = 16;
                    } else if (type == 'i') {
                        base = 8;
                    }
                }
                while (c != -1 && (base == 16 ? std::isxdigit(static_cast<unsigned char>(c)) :
                                                std::isdigit(static_cast<unsigned char>(c)) && c < '0' + base)) {
                    value = static_cast<int>(static_cast<unsigned int>(value) * base + (HexToDec(c) - '0'));
                    digits++;
                    take();
                }
            }
            UnInc(c);
            if (!digits)
                break;
            if (!skip) {
                if (real && size > 0)
                    *va_arg(arglist, double *) = std::atof(text.c_str());
                else if (real)
                    *va_arg(arglist, float *) = static_cast<float>(std::atof(text.c_str()));
                else if (size < 0)
                    *va_arg(arglist, short *) = static_cast<short>(text[0] == '-' ? -value : value);
                else
                    *va_arg(arglist, int *) = text[0] == '-' ? -value : value;
                count++;
            }
        } else {
            c = SkipWhite();
            if (c != type) {
                UnInc(c);
                break;
            }
        }
        matched++;
    }
    return c == -1 && !count && !matched ? -1 : count;
}

int ZeroFile::Inc() const {
    return Getc();
}

int ZeroFile::UnInc(int ch) const {
    return ch == -1 ? -1 : Ungetc(ch);
}

int ZeroFile::SkipWhite() const {
    int c;
    do
        c = Getc();
    while (c != -1 && std::isspace(static_cast<unsigned char>(c)));
    return c;
}

char *ZeroFile::GetBuffer() const {
    return bufBase;
}

ZeroFile::operator int() const {
    return handle || extFile;
}

}  // namespace fswth
