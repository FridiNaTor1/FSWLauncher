#pragma once
#include "fswth/fwd.h"
#include "fswth/input/InputArray.h"
#include "fswth/input/InputSysMapDescription.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

class InputSysMapManager {
public:
    InputSysMapManager(const InputSysMapManager &) = default;
    InputSysMapManager();
    ~InputSysMapManager() = default;
    static unsigned int GetRequiredDataSize();
    bool InitDefaults(void *pData, unsigned int Size);
    bool InitWithData(void *pData, unsigned int Size);
    void Cleanup();
    bool IsValid() const;
    const void *GetDataDump();
    unsigned int GetDataSize() const;
    InputMap *GetInputMap(CRC);
    static InputMapDigitalItem *FindDigitalItem(InputMap *pMap, int LogicalDigitalID);
    InputMap *FindMap(CRC &_MapName);
    void Clear();
    void InitMapTree();
    InputSysMapManager &operator=(const InputSysMapManager &) = default;

    InputArray<InputMap> _InputMap;
    void *_pBeginData;
    unsigned int _DataSize;
};

extern local_players::PerPlayer<InputSysMapManager> g_InputSysMapManager;

}  // namespace fswth
