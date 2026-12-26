#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

struct LogicalIDMap {
    CRC _Name;
    int _id;
    bool (*_fn)(int, int, int, CRC, bool, float);
};

struct InputIDDef {
    CRC _NameCRC;
    union {
        unsigned short _AnalogID;
        unsigned short _DigitalID;
    };
    unsigned char _DeviceID;
    bool _bAnalog;
};

InputIDDef *GetInputIDDef(CRC);
InputIDDef *GetInputIDDefDigital(unsigned char devideID, unsigned short digID);
LogicalIDMap *GetLogicalIDMapItem(LogicalIDMap *IDMap, int size, CRC);
int GetLogicalID(CRC, bool *);
bool (*GetInputCallback(CRC))(int, int, int, CRC, bool, float);
bool (*GetInputCallback(int id, bool analog, bool debug))(int, int, int, CRC, bool, float);

extern LogicalIDMap g_LogicalDigitalIDMap[87];
extern LogicalIDMap g_DebugLogicalDigitalIDMap[24];
extern LogicalIDMap g_LogicalAnalogIDMap[19];
extern LogicalIDMap g_DebugLogicalAnalogIDMap[9];
extern InputIDDef s_InputIDDef[38];

}  // namespace fswth
