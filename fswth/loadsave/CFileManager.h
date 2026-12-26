#pragma once
#include "fswth/fwd.h"

namespace fswth {

namespace CFileManager {

bool Write(const char *filepath, void *buffer, unsigned int sizeofBuffer);
bool Read(const char *filepath, void *buffer, unsigned int sizeofBuffer, uint32_t &readBytes);
void *FindFirst(const char *filepath, CFileData &filedata);
bool FindNext(void *hdl, CFileData &filedata);
bool Findclose(void *hdl);
bool CreateSave(const char *filepath, const wchar *filename, TCreateDisposition disp, TCreationFlags flag,
        char *ofilepath, int filepathsize);
bool DeleteSave(const char *filepath, const wchar *filename);
void DeleteAll(const char *parentDirectory);

}  // namespace CFileManager

enum TCreateDisposition : int {
    eCreateNew, eOpenExisting, eOpenAlways,
};
enum TCreationFlags : int {
    eSaveCopy, eSaveNoCopy,
};

struct CFileData {
    char _szFilename[261];
    char _szSaveGameDirectory[261];
    wchar _szSaveGameName[129];
    char _szFilePath[261];
};

}  // namespace fswth
