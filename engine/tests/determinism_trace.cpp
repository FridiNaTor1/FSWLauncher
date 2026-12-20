// Data-free cross-architecture trace. Compare the exact float bits after
// repeated transforms, including the rounding of each product before addition.
#include "mmi/trig.h"
#include "scene/scene_math.h"
#include "zero/random.h"
#include <bit>
#include <cstdio>

int main() {
    using namespace fsw::scene;
    // Linux x86-64 reference, -fsigned-char -ffp-contract=off.
    constexpr unsigned expected[][4] = {
        {0x72256078, 0xbff185f0, 0xc13b2636, 0xc13689de},
        {0x55666a78, 0xc1593a16, 0x413b84f2, 0x400befcd},
        {0x3bf77478, 0x416cac11, 0x419a876b, 0xc0d283a0},
        {0xa5d87e78, 0xc18a0350, 0xc0ec31d8, 0xc000248e},
    };
    ZeroRandom rng(0x12345678);
    Vec3 p{1, -2, 3};
    for (int i = 0; i < 512; ++i) {
        float s, c;
        MMI::Vu0SinCos(rng.GetRandCentered() * 3.0f, &s, &c);
        Mat4 turn;
        turn.m[0][0] = turn.m[1][1] = c;
        turn.m[0][1] = s;
        turn.m[1][0] = -s;
        turn.m[3][0] = rng.GetRandCentered();
        turn.m[3][1] = rng.GetRandCentered();
        turn.m[3][2] = MMI::TrigAsin(rng.GetRandCentered());
        p = TransformPoint(p, turn);
        if ((i + 1) % 128 != 0) continue;
        const auto& ref = expected[i / 128];
        const auto x = std::bit_cast<unsigned>(p.x), y = std::bit_cast<unsigned>(p.y), z = std::bit_cast<unsigned>(p.z);
        std::printf("%d: %08x %08x %08x %08x\n", i + 1, rng.Seed(), x, y, z);
        if (rng.Seed() != ref[0] || x != ref[1] || y != ref[2] || z != ref[3]) return 1;
    }
}
