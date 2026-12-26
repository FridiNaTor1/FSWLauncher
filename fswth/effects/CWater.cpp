#include "fswth/effects/CWater.h"

#include <cstring>

#include "fswth/effects/FScope.h"
#include "fswth/libraries/graphic/graphicxb/XBWaterManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/physics/CHavokEffects.h"

namespace fswth {

static void ReadFour(FScope &scope, ZeroVector4 &value) {
    value.x = scope.NextArgFloat();
    value.y = scope.NextArgFloat();
    value.z = scope.NextArgFloat();
    value.w = scope.NextArgFloat();
}

static void ReadColour(FScope &scope, ZeroColorValue &value, float alpha) {
    const float r = scope.NextArgFloat() / 255.0f, g = scope.NextArgFloat() / 255.0f;
    value.Set(r, g, scope.NextArgFloat() / 255.0f, alpha);
}

static void ReadFlag(FScope &scope, uint32_t &flags, uint32_t flag) {
    flags = scope.NextArgInteger() ? flags | flag : flags & ~flag;
}

// One water: the material with this name
static void ProcessElement(FScope &scope) {
    const char *name = scope.NextArgString();
    XBWaterElement *element = XBWaterManager::Get().findElement(CRC(name));
    if (!element)
        return;
    std::strncpy(element->lpszName, name, 32);
    XBWaterParms &p = element->parms;
    while (FScope *f = scope.NextFunction()) {
        switch (f->nameCrc.crc) {
        case CRC("uvscroll0").crc:
            p.uvscroll.x = f->NextArgFloat();
            p.uvscroll.y = f->NextArgFloat();
            break;
        case CRC("uvscroll1").crc:
            p.uvscroll.z = f->NextArgFloat();
            p.uvscroll.w = f->NextArgFloat();
            break;
        case CRC("waveHeight").crc: ReadFour(*f, p.waveHeight); break;
        case CRC("waveSpeed").crc: ReadFour(*f, p.waveSpeed); break;
        case CRC("sFreq").crc: ReadFour(*f, p.sFreq); break;
        case CRC("tFreq").crc: ReadFour(*f, p.tFreq); break;
        case CRC("distortionAmount").crc: p.distortionAmt = f->NextArgFloat(); break;
        case CRC("specularColor").crc: ReadColour(*f, p.specularColor, 0.5f); break;
        case CRC("waterColorNear").crc:
        case CRC("waterColor0").crc: ReadColour(*f, p.waterColors[0], 0.75f); break;
        case CRC("waterColorFar").crc:
        case CRC("waterColor1").crc: ReadColour(*f, p.waterColors[1], 0.25f); break;
        case CRC("bloom").crc: ReadFlag(*f, p.dwFlags, 1); break;
        case CRC("reflect").crc: ReadFlag(*f, p.dwFlags, 2); break;
        case CRC("alphablend").crc: ReadFlag(*f, p.dwFlags, 4); break;
        // No level uses these two, and their names are not known: a normal map of its own for the first layer, and the
        // screen behind the water
        case 0xabf93f49: ReadFlag(*f, p.dwFlags, 8); break;
        case 0xfe2956f1: ReadFlag(*f, p.dwFlags, 0x10); break;
        }
    }
    element->bInit = true;
}

void ProcessWaterInfo(FScope *fScope) {
    XBWaterManager &water = XBWaterManager::Get();
    switch (fScope->nameCrc.crc) {
    case CRC("specularMask").crc: water.setSpecularMask(fScope->NextArgFloat()); break;
    case CRC("reflection").crc: water.enableReflections(fScope->NextArgInteger() != 0); break;
    case CRC("reflectionHeight").crc: {
        const float height = fScope->NextArgFloat();
        water.setClipHeight(height);
        CHavokEffects::EnableWater(height);
        break;
    }
    case CRC("element").crc: ProcessElement(*fScope); break;
    }
}

}  // namespace fswth
