// Usage: out/test-voice-banks PRIMARY.iso ALTERNATE.iso EXPECTED_COUNT
// Build with common/host/voice_banks.cpp and portablekit/host/kernel/iso_image.cpp.
// Include portablekit/{host,include,third_party}.
#include "../common/host/voice_banks.hpp"

#include <cassert>
#include <array>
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

    // Scene sequence with a music cue and terminator. Changing the OSS
    // cue base from 1 to 5 must increase the active cue's operand by 4.
    std::array<std::uint8_t, 76> source{};
    source[0x1c] = 48;
    source[48] = 'O';
    source[49] = 'S';
    source[50] = 'S';
    source[51] = ' ';
    source[52] = 28;
    source[56] = 1;
    source[66] = 1;
    source[67] = 10;
    source[75] = 6;
    auto translated = source;
    translated[56] = 5;
    translated[67] = 23;
    assert(mgs::voice_banks::remap_story_cues(source, translated));
    assert(translated[67] == 14);

    constexpr std::string_view directory = "PSP_GAME/USRDIR/oss/";
    for (const auto &name : primary.list(std::string(directory))) {
        if (name.size() < 6 || !name.starts_with("oss_s") || name[5] < '0' || name[5] > '9') continue;
        const auto path = std::string(directory) + name;
        const auto own = primary.find(path);
        const auto donor = alternate.find(path);
        if (!own || !donor || own->directory || donor->directory) continue;
        std::vector<std::uint8_t> source(own->size), replacement(donor->size);
        assert(primary.read(std::uint64_t(own->lba) * primary.kSectorSize, source) == source.size());
        assert(alternate.read(std::uint64_t(donor->lba) * alternate.kSectorSize, replacement) == replacement.size());
        assert(mgs::voice_banks::remap_story_cues(source, replacement));
    }
}
