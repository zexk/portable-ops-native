#pragma once

#include "kernel/iso_image.hpp"

#include <cstdint>
#include <map>
#include <span>
#include <vector>

namespace mgs::voice_banks {

// The donor bytes are indexed by the active disc's bank IDs.
using Banks = std::map<std::uint16_t, std::vector<std::uint8_t>>;
Banks pair(portablekit::IsoImage &active, portablekit::IsoImage &donor);
// Keep donor dialogue and timing, with external cues in the active catalogue.
bool remap_story_cues(std::span<const std::uint8_t> active, std::span<std::uint8_t> donor);

} // namespace mgs::voice_banks
