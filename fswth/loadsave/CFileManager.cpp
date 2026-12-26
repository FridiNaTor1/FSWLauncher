#include "fswth/loadsave/CFileManager.h"

#include "fswth/runtime/unported.h"

namespace fswth {

bool CFileManager::Write(const char *filepath, void *buffer, unsigned int sizeofBuffer) {
    UNPORTED_RETURN("CFileManager::Write", bool);  // answered by engine code: saves are files here
}

bool CFileManager::Read(const char *filepath, void *buffer, unsigned int sizeofBuffer, uint32_t &readBytes) {
    UNPORTED_RETURN("CFileManager::Read", bool);  // answered by engine code: saves are files here
}

void *CFileManager::FindFirst(const char *filepath, CFileData &filedata) {
    UNPORTED_RETURN("CFileManager::FindFirst", void *);  // answered by engine code: saves are files here
}

bool CFileManager::FindNext(void *hdl, CFileData &filedata) {
    UNPORTED_RETURN("CFileManager::FindNext", bool);  // answered by engine code: saves are files here
}

bool CFileManager::Findclose(void *hdl) {
    UNPORTED_RETURN("CFileManager::Findclose", bool);  // no caller in the original
}

bool CFileManager::CreateSave(const char *filepath, const wchar *filename, TCreateDisposition disp,
        TCreationFlags flag, char *ofilepath, int filepathsize) {
    UNPORTED_RETURN("CFileManager::CreateSave", bool);  // no caller in the original
}

bool CFileManager::DeleteSave(const char *filepath, const wchar *filename) {
    UNPORTED_RETURN("CFileManager::DeleteSave", bool);  // no caller in the original
}

void CFileManager::DeleteAll(const char *parentDirectory) {
    UNPORTED("CFileManager::DeleteAll");  // answered by engine code: saves are files here
}

}  // namespace fswth
