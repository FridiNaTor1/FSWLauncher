#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

// The triangles that a descriptor draws, where its object stands in the world. For what is asked of a level while it loads
struct WorldTriangles {
    std::vector<ZeroVector3> places;
    std::vector<uint16_t> corners;  // three numbers of these for each

    // False: it has none, or other ones in each picture
    bool Read(const ZeroRenderDescriptor &Desc, const ZeroMatrix &World);
    size_t Count() const { return corners.size() / 3; }
};

}  // namespace fswth
