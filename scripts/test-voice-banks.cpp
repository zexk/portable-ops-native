// Usage: out/test-voice-banks PRIMARY.iso ALTERNATE.iso EXPECTED_COUNT
// Build with common/host/voice_banks.cpp and portablekit/host/kernel/iso_image.cpp.
// Include portablekit/{host,include,third_party}.
#include "../common/host/voice_banks.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>

int main(int argc, char **argv) {
    assert(argc == 4);
    portablekit::IsoImage primary(argv[1]);
    portablekit::IsoImage alternate(argv[2]);
    const auto banks = mgs::voice_banks::pair(primary, alternate);
    assert(banks.size() == std::stoul(argv[3]));
    std::size_t total = 0;
    for (const auto &[id, bytes] : banks) {
        assert(bytes.size() >= 0x34);
        assert(bytes[0] == 'S' && bytes[1] == 'P');
        assert(id == std::uint16_t(bytes[2] | (bytes[3] << 8)));
        assert(bytes[bytes.size() - 2] == bytes[2] && bytes.back() == bytes[3]);
        total += bytes.size();
    }
    assert(total <= 8u << 20);
}
