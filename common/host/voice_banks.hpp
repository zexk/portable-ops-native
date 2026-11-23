#pragma once

#include "kernel/iso_image.hpp"

#include <cstdint>
#include <map>
#include <vector>

namespace mgs::voice_banks {

// The donor bytes are indexed by the active disc's bank IDs.
using Banks = std::map<std::uint16_t, std::vector<std::uint8_t>>;
Banks pair(portablekit::IsoImage &active, portablekit::IsoImage &donor);

} // namespace mgs::voice_banks
