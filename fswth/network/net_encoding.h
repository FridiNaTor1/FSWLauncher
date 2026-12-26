#pragma once
// The handshakes on the way: field by field in a fixed order and size, little endian, so that every platform reads the
// same (the structures themselves are laid out by the compiler). What arrives is checked before anybody uses it.
#include <string>
#include <string_view>

#include "fswth/fwd.h"

namespace fswth::net_encoding {

std::string Encode(const CNetHandshake &handshake);
bool Decode(std::string_view bytes, CNetHandshake &handshake);

}  // namespace fswth::net_encoding
