#include "managers/random_manager.h"

#include <memory>

#include "ui/profile.h"

namespace {
constexpr int kStreamOrder[] = {4, 0, 5, 6, 1, 2, 3, 7};
std::unique_ptr<CRandomManager> sRandom;
}

CRandomManager* CRandomManager::Get() {
    if (!sRandom) {
        sRandom = std::make_unique<CRandomManager>();
        sRandom->ResetSeeds(0);
    }
    return sRandom.get();
}

void CRandomManager::ResetSeeds(uint32_t seed) {
    for (ZeroRandom& r : m_rand) r.SetSeed(seed);
}

void CRandomManager::Destroy() { sRandom.reset(); }

// Write 0x196b28 and Read 0x196bd8. The stream order differs from the object layout.
void CRandomManager::Write(CBitStream& bits) const {
    for (int i : kStreamOrder) bits.WriteBits(m_rand[i].Seed(), 32);
}

bool CRandomManager::Read(CBitStream& bits) {
    if (bits.Remaining() < 8 * 32) return false;
    for (int i : kStreamOrder) m_rand[i].SetSeed(bits.Read32Bits());
    return true;
}
