#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class CLoadSaveManager {
public:
    static CLoadSaveManager &Get();
    void Cleanup();
    void Setup();
    bool LoadSave(CBitStream *pStream, TLoadSavePass pass);
    bool Save(CBitStream *pStream);
    // Not in the original. The version rises when a save is written another way, or when the levels get or lose objects
    // that are saved (import/canonical.h). An older save is refused: to go on with it, it would be made new here.
    static constexpr uint32_t SAVE_VERSION = 1;
    enum TReadable { READABLE, OLDER, NEWER, DAMAGED, UNREADABLE };  // the last: the file can't be read now
    static TReadable Check(CBitStream *pStream);
    static TReadable s_Last;  // what the last one was, for the message
    // It is one of this level as it is here, and its head is read
    static bool Begin(CBitStream *pStream);
    // The level's objects are all there: they get the numbers that saves name them by
    void NumberLevel();
    bool Load(CBitStream *pStream);
    int AttachCreator(CLoadSave *(*pfCreator)(), CRC);
    CLoadSave *(*GetCreator(int id))();
    bool HasSaved() const;
    CLoadSaveManager(const CLoadSaveManager &) = default;
    CLoadSaveManager();
    ~CLoadSaveManager();
    CLoadSaveManager &operator=(const CLoadSaveManager &) = default;

    int _LoadSaveCreatorCount;
    struct {
        CRC crcName;
        CLoadSave *(*pfCreator)();
    } _LoadSaveCreators[256];
    bool _bHasSaved;
};

int SaveIDCompare(const void *a, const void *b);

}  // namespace fswth
