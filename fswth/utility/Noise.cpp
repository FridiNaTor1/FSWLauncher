#include "fswth/utility/Noise.h"

#include "fswth/runtime/unported.h"

namespace fswth {

unsigned char Noise2D(int x, int y) {
    UNPORTED_RETURN("Noise2D", unsigned char);  // only the drops of CameraDeath
}

unsigned char Noise2DFast(int x, int y) {
    UNPORTED_RETURN("Noise2DFast", unsigned char);  // no caller in the original
}

unsigned char Noise3D(int x, int y, int z) {
    UNPORTED_RETURN("Noise3D", unsigned char);  // no caller in the original
}

}  // namespace fswth
