#pragma once
// The particle effect definitions a level brings (C:/FSW/FSW/Effects/Particles, SLES_531.14): CParticleDesc and
// CParticleState in a platform-neutral form. The PS2 importer (fsw/import/ps2/particle_pak) fills it from the level
// pak's PSE_STATE / PSE_DESCRIPTOR tables; another platform's importer can fill the same structures. Links between
// records are indices into the library's vectors (-1: none) instead of the original's pointers.
//
// CParticleDesc (0xac on the PS2; field names from the Ten Hammers PDB, which has two more floats at +0x98):
//   +0x00 _lName (CRC; every emitter of one effect carries the effect's name)
//   +0x04 _nParticles, +0x08 delta        the emitter's particle count (at most alive): (int)(n + rand * delta)
//   +0x0c _fBirthRate, +0x10 delta        the interval between births (seconds)
//   +0x14 _fLifeTime                      the emitter's lifetime when its states outlive the births
//   +0x18 _fDelay
//   +0x1c _fSize, +0x20 delta             +0x24 _fRotation, +0x28 delta   +0x2c _fRotationSpeed, +0x30 delta
//   +0x34 _fVelocity, +0x38 delta         +0x3c _kPosition, +0x48 delta   +0x54 _kDirection, +0x60 delta
//   +0x6c _eType (4: the flat texture renderer)        +0x70 _lBlendMode (0 normal, 1 additive)
//   +0x74 _lColorType                     +0x78 _kColor (0..255 per channel, RGBA), +0x88 delta
//   +0x98 _crcGeometry (texture or mesh name)
//   +0x9c the geometry type in the pak (0 mesh, 1 texture), replaced by the renderer at CParticleManager::Setup
//   +0xa0 the next emitter of the effect (CParticleManager::CreateEffect walks it), +0xa4 the nested emitter's desc,
//   +0xa8 the first state
// CParticleState (0x74):
//   +0x00 _eMTT (movement: 0 none, 1 acceleration, 2 target velocity, 3 target velocity x scale)
//   +0x04 _fLifetime, +0x08 delta, +0x0c 1 / lifetime   +0x10 _kColor, +0x20 delta   +0x30 _fSize, +0x34 delta
//   +0x38 _kAcceleration, +0x44 delta     +0x50 _kTargetVelocity, +0x5c delta   +0x68 _fVelocityScale, +0x6c delta
//   +0x70 the next state
#include <cstdint>
#include <vector>

#include "scene/scene_math.h"

namespace fsw::effects {

struct ParticleState {
    int movement = 0;
    float lifetime = 0, lifetimeDelta = 0, ooLifetime = 0;
    float colour[4] = {0, 0, 0, 0}, colourDelta[4] = {0, 0, 0, 0};
    float size = 0, sizeDelta = 0;
    scene::Vec3 accel, accelDelta, targetVel, targetVelDelta;
    float velScale = 0, velScaleDelta = 0;
    int next = -1;
};

enum class ParticleGeometry : uint8_t { Mesh = 0, Texture = 1 };

struct ParticleDesc {
    uint32_t name = 0;
    float nParticles = 0, nParticlesDelta = 0;
    float birthRate = 0, birthRateDelta = 0;
    float lifeTime = 0, delay = 0;
    float size = 0, sizeDelta = 0;
    float rotation = 0, rotationDelta = 0;
    float rotationSpeed = 0, rotationSpeedDelta = 0;
    float velocity = 0, velocityDelta = 0;
    scene::Vec3 position, positionDelta, direction, directionDelta;
    int type = 0;
    int blendMode = 0;
    int colourType = 0;
    float colour[4] = {0, 0, 0, 0}, colourDelta[4] = {0, 0, 0, 0};
    uint32_t geometry = 0;  // _crcGeometry: 0 = no renderer
    ParticleGeometry geometryType = ParticleGeometry::Texture;
    int chained = -1, nested = -1, firstState = -1;
    // what the importer resolved for the renderer: the texture's surface (an index into the scene's surface /
    // texture table, -1 when the level has no such surface); meshes stay by name (the object name tree)
    int surface = -1;
};

struct ParticleLibrary {
    std::vector<ParticleDesc> descs;
    std::vector<ParticleState> states;
};

}  // namespace fsw::effects
