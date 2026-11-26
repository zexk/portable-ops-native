#include "voice_banks.hpp"

#define STBI_ONLY_PNG
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>

namespace mgs::voice_banks {
namespace {

using Bytes = std::span<const std::uint8_t>;
using Archive = std::map<std::string, std::vector<std::uint8_t>>;
using portablekit::IsoImage;
constexpr std::size_t kSector = IsoImage::kSectorSize;
constexpr std::uint32_t kMaxBank = 4u << 20;

std::uint16_t half(Bytes bytes, std::size_t at) {
    return std::uint16_t(bytes[at] | (bytes[at + 1] << 8));
}

std::uint32_t word(Bytes bytes, std::size_t at) {
    return half(bytes, at) | (std::uint32_t(half(bytes, at + 2)) << 16);
}

std::size_t align(std::size_t size, std::size_t alignment) {
    return (size + alignment - 1) & ~(alignment - 1);
}

// Both ZAR and DAR start with a four-byte header, then aligned named members.
void members(Bytes file, const auto &visit) {
    for (std::size_t start = 4; start < file.size();) {
        const auto tail = file.subspan(start, std::min<std::size_t>(file.size() - start, 64));
        const auto end = std::find(tail.begin(), tail.end(), 0);
        if (end == tail.end() || end == tail.begin()) return;
        const auto length = std::size_t(end - tail.begin());
        const std::string_view name(reinterpret_cast<const char *>(tail.data()), length);
        const auto size_at = align(start + length + 1, 4);
        const auto payload = align(size_at + 1, 16);
        if (size_at + 4 > file.size() || payload > file.size()) return;
        const auto size = word(file, size_at);
        if (size > file.size() - payload) return;
        visit(name, file.subspan(payload, size));
        start = payload + size + 1;
    }
}

void add(Archive &out, std::string name, Bytes bank) {
    if (bank.size() < 0x34 || bank[0] != 'S' || bank[1] != 'P') return;
    const auto size = word(bank, 4);
    if (size < 0x34 || size > bank.size() || size > kMaxBank) return;
    bank = bank.first(size);
    const auto cue_end = word(bank, 0xc);
    if (bank[size - 4] != 'E' || bank[size - 3] != 'P' || half(bank, 2) != half(bank, size - 2) ||
        cue_end < 0x30 || cue_end > size - 4 || (cue_end - 0x30) % 32) return;
    out.try_emplace(std::move(name), bank.begin(), bank.end());
}

std::vector<std::uint8_t> read(IsoImage &iso, std::uint64_t offset, std::size_t size) {
    std::vector<std::uint8_t> out(size);
    if (iso.read(offset, out) != out.size()) throw std::runtime_error("Incomplete voice disc image");
    return out;
}

void stage_banks(IsoImage &iso, Archive &out) {
    constexpr std::string_view root = "PSP_GAME/USRDIR/stage/";
    for (const auto &stage : iso.list(std::string(root))) {
        const auto entry = iso.find(std::string(root) + stage + "/_zar");
        if (!entry || entry->directory || entry->size < 4 || entry->size > (16u << 20)) continue;
        const auto packed = read(iso, std::uint64_t(entry->lba) * kSector, entry->size);
        const auto size = word(packed, 0);
        if (size < 4 || size > (64u << 20)) continue;
        std::vector<std::uint8_t> archive(size);
        if (stbi_zlib_decode_buffer(reinterpret_cast<char *>(archive.data()), int(size),
                                    reinterpret_cast<const char *>(packed.data() + 4),
                                    int(packed.size() - 4)) != int(size)) continue;
        members(archive, [&](std::string_view name, Bytes data) {
            if (!name.ends_with(".dar")) return;
            members(data, [&](std::string_view file, Bytes bytes) {
                if (file.ends_with(".sep")) add(out, std::string(file), bytes);
            });
        });
    }
}

void slot_banks(IsoImage &iso, Archive &out) {
    const auto entry = iso.find("PSP_GAME/USRDIR/slot.dat");
    if (!entry || entry->directory) return;
    const std::uint64_t start = std::uint64_t(entry->lba) * kSector;
    constexpr std::size_t chunk_size = 1u << 20;
    for (std::size_t chunk = 0; chunk < entry->size; chunk += chunk_size) {
        const auto bytes = read(iso, start + chunk, std::min<std::size_t>(entry->size - chunk, chunk_size));
        for (std::size_t at = 0; at + kSector <= bytes.size(); at += kSector) {
            const auto header = Bytes(bytes).subspan(at, kSector);
            const auto count = word(header, 0);
            if (!count || count >= 200) continue;
            const auto data = chunk + at + kSector;
            if (data >= entry->size) continue;
            bool valid = true, first = true;
            std::size_t previous = 0;
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto key = word(header, 4 + 8 * i);
                if (!key || key >> 24 == 0x7f) continue;
                const auto offset = word(header, 8 + 8 * i) & 0x3fffffffu;
                if (!(key >> 24) || (first && offset != 0) || offset < previous || offset >= entry->size - data) {
                    valid = false;
                    break;
                }
                first = false;
                previous = offset;
            }
            if (!valid || first) continue;
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto key = word(header, 4 + 8 * i);
                if (key >> 24 != 0x37) continue;
                const auto at_bank = data + (word(header, 8 + 8 * i) & 0x3fffffffu);
                if (entry->size - at_bank < 8) continue;
                const auto bank = read(iso, start + at_bank, 8);
                const auto size = word(bank, 4);
                if (bank[0] == 'S' && bank[1] == 'P' && size <= kMaxBank && size <= entry->size - at_bank)
                    add(out, "slot/" + std::to_string(key), read(iso, start + at_bank, size));
            }
        }
    }
}

Archive index(IsoImage &iso) {
    Archive banks;
    stage_banks(iso, banks);
    slot_banks(iso, banks);
    return banks;
}

bool same_recording(Bytes first, Bytes second) {
    if (first.size() != second.size()) return false;
    // The bank number, build date and language stamp can differ even when
    // the samples, cue records and other metadata are byte-identical.
    for (const auto &[begin, end] : std::array<std::pair<std::size_t, std::size_t>, 4>{
            {{4, 0x24}, {0x26, 0x2b}, {0x2d, 0x30}, {0x30, first.size() - 2}}}) {
        if (!std::equal(first.begin() + begin, first.begin() + end, second.begin() + begin)) return false;
    }
    return true;
}

} // namespace

bool remap_story_cues(Bytes active, std::span<std::uint8_t> donor) {
    const auto sequence = [](Bytes bank) -> Bytes {
        if (bank.size() < 0x30) return {};
        const auto start = word(bank, 0x1c);
        if (start > bank.size() - 16 || word(bank, start) != 0x2053534Fu) return {}; // OSS
        const auto size = word(bank, start + 4);
        if (size < 16 || size > bank.size() - start) return {};
        return bank.subspan(start, size);
    };
    const auto external_cues = [](Bytes events) -> std::optional<std::vector<std::size_t>> {
        constexpr std::array<std::size_t, 8> lengths{3, 9, 9, 11, 7, 8, 3, 3};
        std::vector<std::size_t> cues;
        for (std::size_t at = 16; at + 3 <= events.size();) {
            const auto opcode = events[at + 2];
            if (opcode >= lengths.size() || lengths[opcode] > events.size() - at) return std::nullopt;
            if (opcode == 6 || opcode == 7) return cues;
            if (opcode == 1 || opcode == 2 || opcode == 4 || opcode == 5) cues.push_back(at);
            at += lengths[opcode];
        }
        return std::nullopt;
    };

    const auto original = sequence(active);
    const auto replacement = sequence(donor);
    const auto own = external_cues(original);
    const auto theirs = external_cues(replacement);
    if (!own || !theirs || own->size() != theirs->size()) return false;
    if (own->empty()) return true;

    // The player subtracts the OSS header's cue base from the scene's sound
    // ID, then adds each event's operand. Op 3 addresses donor dialogue.
    // Ops 1/2/4/5 address music/effects on the active disc.
    const int delta = int(half(replacement, 8)) - half(original, 8);
    auto target = donor.subspan(word(donor, 0x1c));
    for (std::size_t i = 0; i < own->size(); ++i) {
        const auto from = (*own)[i];
        const auto to = (*theirs)[i];
        const auto opcode = original[from + 2];
        if (opcode != replacement[to + 2]) return false;
        const auto operand = half(original, from + 3);
        const int translated = opcode >= 4 && operand == 0xffffu ? operand : int(operand) + delta;
        if (translated < 0 || translated > 0xffff) return false;
        target[to + 3] = std::uint8_t(translated);
        target[to + 4] = std::uint8_t(translated >> 8);
    }
    return true;
}

Banks pair(IsoImage &active, IsoImage &donor) {
    const auto original = index(active);
    auto replacement = index(donor);
    Banks result;
    for (const auto &[name, source] : original) {
        const auto found = replacement.find(name);
        if (found == replacement.end()) continue;
        auto &bytes = found->second;
        if (word(source, 0xc) != word(bytes, 0xc) || same_recording(source, bytes)) continue;
        const auto id = half(source, 2);
        bytes[2] = bytes[bytes.size() - 2] = source[2];
        bytes[3] = bytes[bytes.size() - 1] = source[3];
        result.try_emplace(id, std::move(bytes));
    }
    return result;
}

} // namespace mgs::voice_banks
