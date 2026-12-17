#pragma once

#include <span>

namespace fsw {
bool InflateVitaPatch(std::span<const char> input, std::span<char> output);
}
