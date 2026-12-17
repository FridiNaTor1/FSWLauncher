#include "import/ps2/particle_pak.h"

#include <cstring>

namespace fsw {

namespace {

constexpr int kStateTable = 20, kDescTable = 21;
constexpr uint32_t kStateSize = 0x74, kDescSize = 0xac;

uint32_t Rd32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
float RdF(const uint8_t* p) {
    float v;
    std::memcpy(&v, p, 4);
    return v;
}
scene::Vec3 RdV(const uint8_t* p) { return {RdF(p), RdF(p + 4), RdF(p + 8)}; }

struct Table {
    uint32_t off = 0, count = 0;
    const uint8_t* data = nullptr;
};

bool GetTable(const PakView& pak, int index, uint32_t elemSize, Table* t, std::string* error) {
    // Use the export stride selected for the platform below.
    // Keep links and table origins in the same address space for Link:
    // PC/Xbox export addresses, PS2 relocated offsets. Pak::load bounds
    // checks the entire table. Xbox's omitted slot is normalized there.
    if (const auto* foreign = pak.Pc()) {
        const auto type = index == kStateTable ? pc::Pak::ParticleState : pc::Pak::ParticleDescriptor;
        t->count = foreign->count(type);
        if (!t->count) return true;
        const auto first = foreign->record(type, 0);
        if (first.size() != elemSize) {
            if (error) *error = "unexpected particle record size " + std::to_string(first.size());
            return false;
        }
        t->data = first.data();
        t->off = pc::Pak::Base + foreign->tableOffset(type);
        return true;
    }
    const uint32_t size = pak.Header(0x0c + 4 * index);
    t->off = pak.Header(0x84 + 4 * index);
    t->count = pak.Header(0xfc + 4 * index);
    if (t->count == 0) return true;
    if (size != elemSize) {
        if (error) *error = "particle table " + std::to_string(index) + ": element size " + std::to_string(size);
        return false;
    }
    if (uint64_t(t->off) + uint64_t(t->count) * elemSize > pak.MainSize()) {
        if (error) *error = "particle table " + std::to_string(index) + " past the main block";
        return false;
    }
    t->data = pak.Main() + t->off;
    return true;
}

// a pointer field: 0 = none, else the element index in `t`; false for anything else
bool Link(uint32_t ptr, const Table& t, uint32_t elemSize, int* out) {
    *out = -1;
    if (ptr == 0) return true;
    if (ptr < t.off || (ptr - t.off) % elemSize) return false;
    const uint32_t i = (ptr - t.off) / elemSize;
    if (i >= t.count) return false;
    *out = int(i);
    return true;
}

}  // namespace

bool LoadParticleLibrary(const PakView& pak, effects::ParticleLibrary* out, std::string* error) {
    *out = {};
    // PC CParticleManager::Setup 0x101ecc90 advances by 47 words.
    // Its texture atlas rectangle precedes the last three links. The
    // native renderer uses the individual texture resolved by geometry
    // CRC, so its UVs still span the whole surface.
    const uint32_t stride = pak.Pc() && !pak.Pc()->xbox() ? 0xbc : kDescSize;
    Table st, dt;
    if (!GetTable(pak, kStateTable, kStateSize, &st, error) || !GetTable(pak, kDescTable, stride, &dt, error))
        return false;
    out->states.resize(st.count);
    for (uint32_t i = 0; i < st.count; ++i) {
        const uint8_t* p = st.data + i * kStateSize;
        effects::ParticleState& s = out->states[i];
        s.movement = int(Rd32(p));
        s.lifetime = RdF(p + 4), s.lifetimeDelta = RdF(p + 8), s.ooLifetime = RdF(p + 0xc);
        for (int k = 0; k < 4; ++k) s.colour[k] = RdF(p + 0x10 + 4 * k), s.colourDelta[k] = RdF(p + 0x20 + 4 * k);
        s.size = RdF(p + 0x30), s.sizeDelta = RdF(p + 0x34);
        s.accel = RdV(p + 0x38), s.accelDelta = RdV(p + 0x44);
        s.targetVel = RdV(p + 0x50), s.targetVelDelta = RdV(p + 0x5c);
        s.velScale = RdF(p + 0x68), s.velScaleDelta = RdF(p + 0x6c);
        if (!Link(Rd32(p + 0x70), st, kStateSize, &s.next)) {
            if (error) *error = "particle state " + std::to_string(i) + ": bad next state";
            return false;
        }
    }
    out->descs.resize(dt.count);
    for (uint32_t i = 0; i < dt.count; ++i) {
        const uint8_t* p = dt.data + i * stride;
        effects::ParticleDesc& d = out->descs[i];
        d.name = Rd32(p);
        d.nParticles = RdF(p + 4), d.nParticlesDelta = RdF(p + 8);
        d.birthRate = RdF(p + 0xc), d.birthRateDelta = RdF(p + 0x10);
        d.lifeTime = RdF(p + 0x14), d.delay = RdF(p + 0x18);
        d.size = RdF(p + 0x1c), d.sizeDelta = RdF(p + 0x20);
        d.rotation = RdF(p + 0x24), d.rotationDelta = RdF(p + 0x28);
        d.rotationSpeed = RdF(p + 0x2c), d.rotationSpeedDelta = RdF(p + 0x30);
        d.velocity = RdF(p + 0x34), d.velocityDelta = RdF(p + 0x38);
        d.position = RdV(p + 0x3c), d.positionDelta = RdV(p + 0x48);
        d.direction = RdV(p + 0x54), d.directionDelta = RdV(p + 0x60);
        d.type = int(Rd32(p + 0x6c));
        d.blendMode = int(Rd32(p + 0x70));
        d.colourType = int(Rd32(p + 0x74));
        for (int k = 0; k < 4; ++k) d.colour[k] = RdF(p + 0x78 + 4 * k), d.colourDelta[k] = RdF(p + 0x88 + 4 * k);
        d.geometry = Rd32(p + 0x98);
        d.geometryType = Rd32(p + 0x9c) == 0 ? effects::ParticleGeometry::Mesh : effects::ParticleGeometry::Texture;
        const uint8_t* links = p + stride - 12;
        if (!Link(Rd32(links), dt, stride, &d.chained) || !Link(Rd32(links + 4), dt, stride, &d.nested) ||
            !Link(Rd32(links + 8), st, kStateSize, &d.firstState)) {
            if (error) *error = "particle descriptor " + std::to_string(i) + ": bad link";
            return false;
        }
        if (d.geometry && d.geometryType == effects::ParticleGeometry::Texture) d.surface = pak.FindSurfaceById(d.geometry);
    }
    return true;
}

}  // namespace fsw
