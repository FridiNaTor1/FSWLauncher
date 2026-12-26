#include "fswth/input/InputSysMapDescription.h"

#include <cstring>
#include <string>
#include <vector>

#include "fswth/input/InputArray.h"
#include "fswth/input/InputSysDefs.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/runtime/strings.h"

namespace fswth {

void *g_InputSysMapDescriptionSpace;
bool g_bMapsInitialized;
InputArray<InputSysMapDescription> g_InputSysMapDescription;
ZeroList<InputMapData> g_InputMapDataList;

static const char SEPARATORS[] = " =,\"\r\n\t()";

void AddInput(InputMapData *pInputMapData, CRC physicalID, CRC logicalID, CRC digitalEvent, CRC action, CRC param,
        CRC remapTag) {
    if (const InputIDDef *physical = GetInputIDDef(physicalID))
        AddInput(pInputMapData, physical->_DeviceID, digitalEvent == CRC("ANALOG") ? physical->_AnalogID : physical->_DigitalID,
                logicalID, digitalEvent, action, param, remapTag);
}

void AddInput(InputMapData *pInputMapData, unsigned char device, unsigned short id, CRC logicalID, CRC digitalEvent,
        CRC action, CRC param, CRC remapTag) {
    bool debug;
    const int logical = GetLogicalID(logicalID, &debug);
    if (logical < 0)  // the PC's file has some that this program doesn't
        return;
    if (digitalEvent == CRC("ANALOG")) {
        InputMapAnalogItem item;
        item._DeviceIndex = device;
        item._PhysicalID = id;
        item._LogicalID = static_cast<unsigned short>(logical);
        item._AnalogAxis = digitalEvent.crc;
        item._Action = action.crc;
        item._Param = param.crc;
        item._crcRemapTag = remapTag.crc;
        pInputMapData->_AnalogMap.Append(item);
        return;
    }
    InputMapDigitalItem item;
    item._DeviceIndex = device;
    item._PhysicalID = id;
    item._LogicalID = static_cast<unsigned short>(logical);
    if (digitalEvent == CRC("DOWN"))
        item._Event = INPUT_EVENT_DIGITAL_DOWN;
    else if (digitalEvent == CRC("UP"))
        item._Event = INPUT_EVENT_DIGITAL_UP;
    else if (digitalEvent == CRC("HOLD"))
        item._Event = INPUT_EVENT_DIGITAL_REPEAT;
    item._Action = action.crc;
    item._Param = param.crc;
    item._crcRemapTag = remapTag.crc;
    pInputMapData->_DigitalMap.Append(item);
}

// The PC's file has the controller too, but leaves out what its program does another way: the menus with the stick, the
// title that waits for a controller, the films of the title and the radar of a replay. The port's own lines for those.
static const struct {
    const char *map, *next, *button, *event, *id;
} PAD_LINES[] = {
    {"MENU_COMMON", "COMMON", "LSTICK_UP", "DOWN", "MENU_UP"},
    {"MENU_COMMON", "COMMON", "LSTICK_DOWN", "DOWN", "MENU_DOWN"},
    {"MENU_COMMON", "COMMON", "LSTICK_LEFT", "DOWN", "MENU_LEFT"},
    {"MENU_COMMON", "COMMON", "LSTICK_RIGHT", "DOWN", "MENU_RIGHT"},
    {"MENU_COMMON", "COMMON", "BACK", "DOWN", "MENU_BACK"},
    {"MENU_COMMON", "COMMON", "LTHUMB", "DOWN", "MENU_LTHUMB"},
    {"MENU_COMMON", "COMMON", "RTHUMB", "DOWN", "MENU_RTHUMB"},
    {"MENU_COMMON", "COMMON", "RSTICK_X", "ANALOG", "MENU_X"},
    {"MENU_COMMON", "COMMON", "RSTICK_Y", "ANALOG", "MENU_Y"},
    {"MENU_COMMON", "COMMON", "LTRIG_A", "ANALOG", "MENU_Z"},
    {"MENU_COMMON", "COMMON", "XTRA0", "DOWN", "MENU_BLACK"},  // the file has these two the other way round
    {"MENU_COMMON", "COMMON", "XTRA1", "DOWN", "MENU_WHITE"},
    {"ATTRACT", "COMMON", "START_00", "DOWN", "START_00"},
    {"ATTRACT", "COMMON", "START_01", "DOWN", "START_01"},
    {"ATTRACT", "COMMON", "START_02", "DOWN", "START_02"},
    {"ATTRACT", "COMMON", "START_03", "DOWN", "START_03"},
    {"ATTRACT", "COMMON", "ACTION_00", "DOWN", "SKIP_VIDEO"},
    {"ATTRACT", "COMMON", "START_00", "DOWN", "SKIP_VIDEO"},
    {"ATTRACT", "COMMON", "ACTION_01", "DOWN", "SKIP_VIDEO"},
    {"ATTRACT", "COMMON", "START_01", "DOWN", "SKIP_VIDEO"},
    {"ATTRACT", "COMMON", "ACTION_02", "DOWN", "SKIP_VIDEO"},
    {"ATTRACT", "COMMON", "START_02", "DOWN", "SKIP_VIDEO"},
    {"ATTRACT", "COMMON", "ACTION_03", "DOWN", "SKIP_VIDEO"},
    {"ATTRACT", "COMMON", "START_03", "DOWN", "SKIP_VIDEO"},
    {"REPLAY_DISPLAY", nullptr, "START", "DOWN", "REPLAY_OPEN_MENU"},
    {"REPLAY_RADAR", "RADAR_BASE", "ACTION", "DOWN", "REPLAY_RADAR_SELECT"},
    {"REPLAY_RADAR", "RADAR_BASE", "Y", "UP", "REPLAY_RADAR_SELECT"},
    {"REPLAY_RADAR", "RADAR_BASE", "CANCEL", "DOWN", "REPLAY_CLOSE_RADAR"},
};

static void AddPadLines() {
    for (const auto &line : PAD_LINES) {
        InputMapData *pMap = nullptr;
        for (auto *node = g_InputMapDataList.GetFirst(); node; node = node->next)
            if (node->info._MapName == CRC(line.map))
                pMap = &node->info;
        if (!pMap) {
            pMap = &g_InputMapDataList.Append()->info;
            pMap->_MapName = CRC(line.map);
            if (line.next)
                pMap->_NextMapName = CRC(line.next);
        }
        const char *const test = !std::strcmp(line.map, "REPLAY_DISPLAY") ? "CineractiveAction"
                : !std::strcmp(line.map, "REPLAY_RADAR") ? "ActionNoBlock" : "Action";
        AddInput(pMap, CRC(line.button), CRC(line.id), CRC(line.event), CRC(test), CRC("0"), CRC(""));
    }
}

// [InputMap] sections: Name, NextMap, then lines of a button and what it does:
//     Button = [RemapTag tag] action event logicalID param ...
void LoadInputMapINI() {
    ZeroFile file("xbox_controls.ini", "rb");
    const bool pc = !file;
    if (pc)
        file.OpenFile("pc_controls.ini", "rb");
    if (!file)
        return;
    InputMapData *map = nullptr;
    char line[256];
    while (!file.Eof()) {
        file.Gets(line, sizeof line);
        std::vector<std::string> words;
        for (const char *at = line; *(at += std::strspn(at, SEPARATORS)); at += words.back().size())
            words.emplace_back(at, std::strcspn(at, SEPARATORS));
        if (words.empty())
            continue;
        if (!str::CompareNoCase(words[0].c_str(), "[InputMap]")) {
            map = &g_InputMapDataList.Append()->info;
            continue;
        }
        if (!map)
            continue;
        const auto word = [&](size_t i) { return CRC(words[i].c_str()); };
        if (pc && map->_MapName == CRC("MENU_COMMON") && (word(0) == CRC("XTRA0") || word(0) == CRC("XTRA1")))
            continue;
        if (word(0) == CRC("Name")) {
            if (words.size() > 1)
                map->_MapName = word(1);
            continue;
        }
        if (word(0) == CRC("NextMap")) {
            if (words.size() > 1)
                map->_NextMapName = word(1);
            continue;
        }
        for (size_t i = 1; i < words.size(); i += 4) {
            CRC remapTag("");
            if (word(i) == CRC("RemapTag")) {
                if (i + 2 >= words.size())
                    break;
                remapTag = word(i + 1);
                i += 2;
            }
            if (i + 3 >= words.size())
                break;
            AddInput(map, word(0), word(i + 2), word(i + 1), word(i), word(i + 3), remapTag);
        }
    }

    if (pc)
        AddPadLines();
    mission_mouse::AddInputMaps();

    // One block with the descriptions and then every map's items
    unsigned int size = g_InputMapDataList.GetCount() * sizeof(InputSysMapDescription);
    for (auto *node = g_InputMapDataList.GetFirst(); node; node = node->next)
        size += node->info._DigitalMap.GetCount() * sizeof(InputMapDigitalItem) +
                node->info._AnalogMap.GetCount() * sizeof(InputMapAnalogItem);
    ::operator delete(g_InputSysMapDescriptionSpace);
    g_InputSysMapDescriptionSpace = ::operator new(size);
    std::memset(g_InputSysMapDescriptionSpace, 0, size);
    char *at = static_cast<char *>(g_InputSysMapDescriptionSpace);
    const unsigned int count = g_InputMapDataList.GetCount();
    g_InputSysMapDescription.Init(reinterpret_cast<InputSysMapDescription *>(at), count, count);
    at += count * sizeof(InputSysMapDescription);
    unsigned int index = 0;
    for (auto *node = g_InputMapDataList.GetFirst(); node; node = node->next, index++) {
        InputSysMapDescription &description = g_InputSysMapDescription[index];
        description._MapName = node->info._MapName;
        description._NextMapName = node->info._NextMapName;
        const auto take = [&at](auto &list, auto &array, unsigned int &maxSize) {
            maxSize = list.GetCount();
            auto *items = reinterpret_cast<decltype(&array[0])>(at);
            array.Init(items, maxSize, maxSize);
            at += maxSize * sizeof *items;
            for (auto *item = list.GetFirst(); item; item = item->next)
                *items++ = item->info;
        };
        take(node->info._DigitalMap, description._Digital, description._DigitalMaxSize);
        take(node->info._AnalogMap, description._Analog, description._AnalogMaxSize);
    }
}

void InputSysMapDescriptionInit() {
    if (!g_bMapsInitialized) {
        LoadInputMapINI();
        g_bMapsInitialized = true;
    }
}

bool RemapInput(CRC remapTag, unsigned char devideID, unsigned short digID) {
    bool found = false;
    for (auto *map = g_InputMapDataList.GetFirst(); map; map = map->next)
        for (auto *item = map->info._DigitalMap.GetFirst(); item; item = item->next)
            if (item->info._DeviceIndex == devideID && item->info._crcRemapTag == remapTag.crc) {
                item->info._PhysicalID = digID;
                found = true;
            }
    return found;
}

InputMapDigitalItem *FindDigitalRemapTag(CRC remapTag, unsigned char DeviceIndex) {
    for (auto *map = g_InputMapDataList.GetFirst(); map; map = map->next)
        for (auto *item = map->info._DigitalMap.GetFirst(); item; item = item->next)
            if (item->info._DeviceIndex == DeviceIndex && item->info._crcRemapTag == remapTag.crc)
                return &item->info;
    return nullptr;
}

InputMapAnalogItem *FindAnalogRemapTag(CRC remapTag) {
    for (auto *map = g_InputMapDataList.GetFirst(); map; map = map->next)
        for (auto *item = map->info._AnalogMap.GetFirst(); item; item = item->next)
            if (item->info._crcRemapTag == remapTag.crc)
                return &item->info;
    return nullptr;
}

InputMapAnalogItem::InputMapAnalogItem() :
    _DeviceIndex(0), _PhysicalID(0), _LogicalID(0), _AnalogAxis(0), _Action(0), _Param(0), _crcRemapTag(0) {}

InputMapDigitalItem::InputMapDigitalItem() :
    _DeviceIndex(0), _PhysicalID(0), _Event(), _Action(0), _LogicalID(0), _Param(0), _bPhysical(false),
    _bLogical(false), _bPrevLogical(false), _bWaitForClear(false), _crcRemapTag(0) {}

InputMap::InputMap() : _pNextMap(nullptr) {}

void InputMap::SetNextMap(InputMap *value) {
    _pNextMap = value;  // inlined
}

InputMap *InputMap::GetNextMap() const {
    return _pNextMap;  // inlined
}

void InputMap::SetNextMapName(CRC value) {
    _NextMapName = value;  // inlined
}

CRC InputMap::GetNextMapName() const {
    return _NextMapName;  // inlined
}

InputMapData::InputMapData() = default;

}  // namespace fswth
