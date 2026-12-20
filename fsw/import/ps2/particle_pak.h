#pragma once
// PS2 importer: a level pak's particle effect definitions (effects/particle_data.h) as LoadWLD 0x16c510 hands them
// to CParticleManager::Setup 0x2a9040: the WldHeader's object table 21 (PSE_DESCRIPTOR: table +0xd8, count +0x150,
// element size +0x60 = 0xac; DAT_00715188 / DAT_00715200 in the header copy at 0x7150b0) with the states of table 20
// (PSE_STATE: +0xd4 / +0x14c / +0x5c = 0x74). Pointers (relocated by LoadLevel) are main-block offsets here and
// become indices. A texture geometry is resolved to its surface as the renderer's constructor does it
// (CParticleStandardTextureRenderer: ZeroVideo vtable +0x74 = XBVideo::UseSurface(unsigned) by the CRC).
#include <string>

#include "effects/particle_data.h"
#include "main/pakview.h"

namespace fsw {

// False (and *error) when a table does not fit the pak or a link points outside its table.
bool LoadParticleLibrary(const PakView& pak, effects::ParticleLibrary* out, std::string* error);

}  // namespace fsw
