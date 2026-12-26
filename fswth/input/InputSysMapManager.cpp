#include "fswth/input/InputSysMapManager.h"

#include <cstring>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/input/InputSysMapDescription.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

local_players::PerPlayer<InputSysMapManager> g_InputSysMapManager;

// The block of memory with every map: this, the maps, the digital and then the analog items
struct InputMapDump {
    static constexpr unsigned int MAGIC = 0x27ade943;
    unsigned int magic;
    unsigned int count;
};

unsigned int InputSysMapManager::GetRequiredDataSize() {
    InputSysMapDescriptionInit();
    unsigned int size = sizeof(InputMapDump) + g_InputSysMapDescription.GetMaxSize() * sizeof(InputMap);
    for (unsigned int i = 0; i < g_InputSysMapDescription.GetMaxSize(); i++)
        size += g_InputSysMapDescription[i]._DigitalMaxSize * sizeof(InputMapDigitalItem) +
                g_InputSysMapDescription[i]._AnalogMaxSize * sizeof(InputMapAnalogItem);
    return size;
}

bool InputSysMapManager::InitDefaults(void *pData, unsigned int Size) {
    if (_pBeginData)
        return false;
    InputSysMapDescriptionInit();
    _pBeginData = pData;
    _DataSize = GetRequiredDataSize();
    if (_DataSize > Size) {
        Cleanup();
        return false;
    }
    std::memset(pData, 0, _DataSize);
    const unsigned int count = g_InputSysMapDescription.GetMaxSize();
    InputMapDump *dump = static_cast<InputMapDump *>(pData);
    dump->magic = InputMapDump::MAGIC;
    dump->count = count;
    InputMap *maps = reinterpret_cast<InputMap *>(dump + 1);
    _InputMap.Init(maps, count, count);
    InputMapDigitalItem *digital = reinterpret_cast<InputMapDigitalItem *>(maps + count);
    for (unsigned int i = 0; i < count; i++) {
        const InputSysMapDescription &description = g_InputSysMapDescription[i];
        InputMap &map = _InputMap[i];
        map._MapName = description._MapName;
        map._NextMapName = description._NextMapName;
        map._DigitalMap.Init(digital, description._DigitalMaxSize, description._Digital.GetSize());
        for (unsigned int j = 0; j < description._Digital.GetSize(); j++)
            digital[j] = description._Digital[j];
        digital += description._DigitalMaxSize;
    }
    InputMapAnalogItem *analog = reinterpret_cast<InputMapAnalogItem *>(digital);
    for (unsigned int i = 0; i < count; i++) {
        const InputSysMapDescription &description = g_InputSysMapDescription[i];
        _InputMap[i]._AnalogMap.Init(analog, description._AnalogMaxSize, description._Analog.GetSize());
        for (unsigned int j = 0; j < description._Analog.GetSize(); j++)
            analog[j] = description._Analog[j];
        analog += description._AnalogMaxSize;
    }
    InitMapTree();
    return true;
}

bool InputSysMapManager::InitWithData(void *pData, unsigned int Size) {
    if (_pBeginData)
        return false;
    _pBeginData = pData;
    const InputMapDump *dump = static_cast<InputMapDump *>(pData);
    if (dump->magic != InputMapDump::MAGIC) {
        Cleanup();
        return false;
    }
    InputMap *maps = reinterpret_cast<InputMap *>(static_cast<InputMapDump *>(pData) + 1);
    _InputMap.Init(maps, dump->count, dump->count);
    InitMapTree();
    char *at = reinterpret_cast<char *>(maps + dump->count);
    const char *end = static_cast<char *>(pData) + Size;
    if (at > end) {
        Cleanup();
        return false;
    }
    for (unsigned int i = 0; i < _InputMap.GetSize(); i++) {
        _InputMap[i]._DigitalMap.ForceDataPointer(reinterpret_cast<InputMapDigitalItem *>(at));
        at += _InputMap[i]._DigitalMap.GetMaxSize() * sizeof(InputMapDigitalItem);
    }
    for (unsigned int i = 0; i < _InputMap.GetSize(); i++) {
        _InputMap[i]._AnalogMap.ForceDataPointer(reinterpret_cast<InputMapAnalogItem *>(at));
        at += _InputMap[i]._AnalogMap.GetMaxSize() * sizeof(InputMapAnalogItem);
    }
    if (at > end) {
        Cleanup();
        return false;
    }
    return true;
}

void InputSysMapManager::Cleanup() {
    if (!_pBeginData)
        return;
    g_InputMapDataList.RemoveAll();
    ::operator delete(g_InputSysMapDescriptionSpace);
    g_InputSysMapDescriptionSpace = nullptr;
    Clear();
}

InputMapDigitalItem *InputSysMapManager::FindDigitalItem(InputMap *pMap, int LogicalDigitalID) {
    for (; pMap; pMap = pMap->_pNextMap)
        for (unsigned int i = 0; i < pMap->_DigitalMap.GetSize(); i++)
            if (pMap->_DigitalMap[i]._LogicalID == LogicalDigitalID)
                return &pMap->_DigitalMap[i];
    return nullptr;
}

InputMap *InputSysMapManager::FindMap(CRC &_MapName) {
    return GetInputMap(_MapName);
}

void InputSysMapManager::Clear() {
    _InputMap.Cleanup();
    _pBeginData = nullptr;
    _DataSize = 0;
    g_bMapsInitialized = false;
}

void InputSysMapManager::InitMapTree() {
    for (unsigned int i = 0; i < _InputMap.GetSize(); i++)
        _InputMap[i]._pNextMap = GetInputMap(_InputMap[i]._NextMapName);
}

InputMap *InputSysMapManager::GetInputMap(CRC name) {
    for (unsigned int i = 0; i < _InputMap.GetSize(); i++)
        if (_InputMap[i]._MapName == name)
            return &_InputMap[i];
    return nullptr;
}

bool InputSysMapManager::IsValid() const {
    return _pBeginData != nullptr;
}

const void *InputSysMapManager::GetDataDump() {
    return _pBeginData;
}

unsigned int InputSysMapManager::GetDataSize() const {
    return _DataSize;  // inlined
}

// The descriptions are those of all players and stay: Clear would have them read a second time
InputSysMapManager::InputSysMapManager() : _pBeginData(nullptr), _DataSize(0) {
}

}  // namespace fswth
