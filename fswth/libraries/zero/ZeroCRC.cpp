#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

unsigned int CalcCRC(const void *buff, unsigned int len, unsigned int crc) {
    if (!buff)
        return crc;
    crc = ~crc;
    for (const unsigned char *p = static_cast<const unsigned char *>(buff); len; len--, p++)
        crc = crc << 8 ^ zeroCRCTable.table32[*p ^ crc >> 24];
    return ~crc;
}

}  // namespace fswth
