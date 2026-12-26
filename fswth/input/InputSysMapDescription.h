#pragma once
#include "fswth/fwd.h"
#include "fswth/input/InputArray.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

enum InputEventDigitalType : int {
    INPUT_EVENT_DIGITAL_DOWN = 1, INPUT_EVENT_DIGITAL_UP = 16, INPUT_EVENT_DIGITAL_REPEAT = 256,
};

struct InputMapDigitalItem {
    InputMapDigitalItem();

    unsigned char _DeviceIndex;
    unsigned short _PhysicalID;
    InputEventDigitalType _Event;
    int _Action;
    unsigned short _LogicalID;
    int _Param;
    bool _bPhysical;
    bool _bLogical;
    bool _bPrevLogical;
    bool _bWaitForClear;
    unsigned int _crcRemapTag;
};

struct InputMapAnalogItem {
    InputMapAnalogItem();

    unsigned char _DeviceIndex;
    unsigned short _PhysicalID;
    unsigned short _LogicalID;
    int _AnalogAxis;
    int _Action;
    int _Param;
    unsigned int _crcRemapTag;
};

class InputMap {
public:
    InputMap(const InputMap &) = default;
    InputMap();
    ~InputMap() = default;
    void SetNextMap(InputMap *);
    InputMap *GetNextMap() const;
    void SetNextMapName(CRC);
    CRC GetNextMapName() const;
    InputMap &operator=(const InputMap &) = default;

    CRC _MapName;
    CRC _NextMapName;
    InputArray<InputMapDigitalItem> _DigitalMap;
    InputArray<InputMapAnalogItem> _AnalogMap;
    InputMap *_pNextMap;
};

struct InputMapData {
    InputMapData(const InputMapData &) = default;
    InputMapData();
    InputMapData &operator=(const InputMapData &) = default;

    CRC _MapName;
    CRC _NextMapName;
    ZeroList<InputMapDigitalItem> _DigitalMap;
    ZeroList<InputMapAnalogItem> _AnalogMap;
};

struct InputSysMapDescription {
    CRC _MapName;
    CRC _NextMapName;
    InputArray<InputMapDigitalItem> _Digital;
    unsigned int _DigitalMaxSize;
    InputArray<InputMapAnalogItem> _Analog;
    unsigned int _AnalogMaxSize;
};

void AddInput(InputMapData *pInputMapData, CRC, CRC, CRC, CRC, CRC, CRC);
void AddInput(InputMapData *pInputMapData, unsigned char device, unsigned short id, CRC, CRC, CRC, CRC, CRC);
void LoadInputMapINI();
void InputSysMapDescriptionInit();
bool RemapInput(CRC, unsigned char, unsigned short);
InputMapDigitalItem *FindDigitalRemapTag(CRC, unsigned char);
InputMapAnalogItem *FindAnalogRemapTag(CRC);

extern void *g_InputSysMapDescriptionSpace;
extern bool g_bMapsInitialized;
extern InputArray<InputSysMapDescription> g_InputSysMapDescription;
extern ZeroList<InputMapData> g_InputMapDataList;

}  // namespace fswth
