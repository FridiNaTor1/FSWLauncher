#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

inline const float BRUSHPASTDIST = 0.7f;
inline const float EMPLACEDWEAPONDOTARC = 0.96f;
inline const float MEDCOVER = 1.4f;
inline const float CAM_EPSILON = 1e-06f;
inline const float DEADZONE = 0.5f;
inline const float SUBTITLELIFE = 4.0f;
inline const float TRANSITION_TIME = 0.25f;
inline const float PI = 3.1415927f;
inline const float LOWCOVER = 1.0f;
inline const float HICOVER = 10.0f;
inline const float DEFAULT_METERS_PER_GRID = 8.0f;
inline const float HUGE_NUMBER = 1e+30f;
inline const float EPSILON = 0.0001f;
inline char g_szReplayFileName[14] = "Z:\\TEMPREPLAY";
inline CRC FACTION_CLEAR = CRC(-1);
inline CRC NO_SLOT = CRC(-1);
inline CRC ATTACHMENT_NODE_CRC("sld1_ct_thorA");
inline CRC CRC_ANYLEVEL;
inline CRC NO_VALUE = CRC("<None>");
inline CRC ANY_FACTION("ANY_FACTION");
inline CRC NO_FACTION("NO_FACTION");
inline CRC CONSOLE_FONT("CONSOLE");
inline const float GRIDS_PER_METER = 0.125f;
inline const unsigned int PTREE_ID = 1095516492;

}  // namespace fswth
