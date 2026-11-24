#pragma once

#include "camera.hpp"
#include "kernel/kernel.hpp"
#include "match_rules.hpp"
#include "soldier_types.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <span>

namespace mgs::match_soldiers {

constexpr unsigned kType = 4, kTag = 0x21;
constexpr std::uint8_t kMagic = 0xe9, kHostMagic = 0xea, kEdition = 0x07;
constexpr std::uint32_t kGeneric = 20;

// The magic (kHostMagic on the host's own record), then the edition in the
// low three bits and match_rules' flags above them. Releases up to
// 0.1.0-rc2 read a flagged stamp or the host's magic as no stamp.
inline bool stamp(std::span<std::uint8_t> fields, mpo_release edition, std::uint8_t flags = 0,
                  std::uint8_t magic = kMagic) {
    if (fields[0] || fields[1] || edition < MPO_PO_US || edition > MPO_POP_EU) return false;
    fields[0] = magic;
    fields[1] = static_cast<std::uint8_t>(edition | (flags & ~kEdition));
    return true;
}

inline bool stamped(std::uint8_t magic) { return magic == kMagic || magic == kHostMagic; }

inline bool translate(std::span<std::uint8_t> record, mpo_release target) {
    const auto source = static_cast<mpo_release>(record[kTag + 1] & kEdition);
    if (!stamped(record[kTag]) || source < MPO_PO_US || source > MPO_POP_EU) return false;
    record[kTag] = record[kTag + 1] = 0;
    if (source == target) return true;
    const auto type = std::uint32_t(record[kType]) | std::uint32_t(record[kType + 1]) << 8u |
                      std::uint32_t(record[kType + 2]) << 16u | std::uint32_t(record[kType + 3]) << 24u;
    const int mapped = mpo_soldier_type(source, target, type);
    // ORIGINAL already shares the base roster numbering across the two games.
    // Preserve those records and fall back for nonportable models.
    if ((source >= MPO_POP_US) != (target >= MPO_POP_US) && type <= 45u &&
        mpo_soldier_type(target, target, type) >= 0)
        return true;
    record[kType] = static_cast<std::uint8_t>(mapped < 0 ? kGeneric : mapped);
    record[kType + 1] = record[kType + 2] = record[kType + 3] = 0;
    return true;
}

struct Sites {
    std::uint32_t compress{}, publish{}, lookup{};
    std::uint32_t compress_return{}, publish_return{}, apply_return{}, local_publish_return{};
    unsigned publish_saved_ra{}, apply_record_register{};
};

constexpr std::uint32_t shape(std::uint32_t word) {
    switch (word >> 26) {
    case 1: case 4: case 5: case 6: case 7: return word & 0xffff0000u;
    default: return code_shape(word);
    }
}

inline std::optional<Sites> find_sites(std::uint32_t base, std::span<const std::uint8_t> code, bool plus) {
    constexpr std::uint32_t po_apply[]{
        0x27bd0000u, 0x30a200ffu, 0xafb40000u, 0x0080a021u, 0x00402021u, 0xafb30000u, 0x00a09821u,
        0xafb20000u, 0x00c09021u};
    constexpr std::uint32_t pop_apply[]{
        0x27bd0000u, 0x30a200ffu, 0xafb40000u, 0x0080a021u, 0x00402021u, 0xafb30000u, 0x00a09821u,
        0xafb10000u, 0x00c08821u, 0xafb00000u, 0xafbf0000u, 0x0c000000u, 0xafb20000u, 0x10400000u};
    constexpr std::uint32_t po_publish[]{
        0x27bd0000u, 0xafb00000u, 0x30b000ffu, 0x02002021u, 0xafb10000u, 0x00c08821u, 0xafbf0000u,
        0xafb20000u, 0x0c000000u, 0x00e09021u, 0x8e270000u, 0x00402021u, 0x24050000u};
    constexpr std::uint32_t pop_publish[]{
        0x27bd0000u, 0xafb10000u, 0x30b100ffu, 0x02202021u, 0xafb20000u, 0x00c09021u, 0xafbf0000u,
        0xafb00000u, 0x0c000000u, 0x00e08021u, 0x8e470000u, 0x00402021u, 0x24050000u};
    constexpr std::uint32_t po_send[]{
        0x02402021u, 0x0c000000u, 0x24050000u, 0x0c000000u, 0x00408821u, 0x00402821u, 0x02002021u,
        0x0c000000u, 0x02203021u, 0x0c000000u};
    constexpr std::uint32_t pop_send[]{
        0x02002021u, 0x24050000u, 0x0c000000u, 0, 0x0c000000u, 0x00408821u, 0x00402821u, 0x02602021u,
        0x0c000000u, 0x02203021u};

    const auto apply = find_shape(code, plus ? std::span<const std::uint32_t>(pop_apply) : po_apply, shape);
    if (!apply) return std::nullopt;
    const auto publish = find_shape(code, plus ? std::span<const std::uint32_t>(pop_publish) : po_publish, shape);
    const auto send = find_shape(code, plus ? std::span<const std::uint32_t>(pop_send) : po_send, shape);
    if (!publish || !send) return std::nullopt;

    const auto word = [&](std::uint32_t offset) {
        std::uint32_t value{};
        if (offset + sizeof value <= code.size()) std::memcpy(&value, code.data() + offset, sizeof value);
        return value;
    };
    const auto callee = [&](std::uint32_t offset) -> std::uint32_t {
        const auto jal = word(offset);
        if ((jal >> 26u) != 3u) return 0;
        return ((base + offset + 4u) & 0xf0000000u) | ((jal & 0x03ffffffu) << 2u);
    };
    const auto compress_call = *send + (plus ? 8u : 4u);
    const auto publish_call = *publish + (plus ? 0xf4u : 0xdcu);
    const auto lookup_call = *apply + 0x2cu;
    // Verify the size of the record and the exact three-byte replicated field.
    if (word(plus ? compress_call - 4 : compress_call + 4) != 0x24050088u ||
        word(publish_call - (plus ? 8u : 4u)) != 0x24050111u)
        return std::nullopt;
    std::uint32_t local_publish = 0;
    for (std::uint32_t at = compress_call - std::min(compress_call, 0x140u); at < compress_call; at += 4) {
        if (callee(at) != base + *publish) continue;
        if (local_publish) return std::nullopt;
        local_publish = base + at + 8;
    }
    const auto compress = callee(compress_call), copy_fields = callee(publish_call), lookup = callee(lookup_call);
    if (!local_publish || !compress || !copy_fields || !lookup || compress >= base || copy_fields >= base || lookup >= base)
        return std::nullopt;
    return Sites{compress, copy_fields, lookup, base + compress_call + 8, base + publish_call + 8,
                 base + lookup_call + 8, local_publish, plus ? 0x1cu : 0xcu, plus ? 17u : 18u};
}

inline Sites sites;
inline mpo_release edition = MPO_RELEASE_UNKNOWN;
inline std::uint32_t scratch = 0;
inline psprecomp::Runtime::RecompiledFunction original_compress{}, original_publish{}, original_lookup{};

inline void compress(psprecomp::CorpusRuntime &rt, psprecomp::AllegrexContext &ctx) {
    if (sites.compress_return && ctx.gpr[31] == sites.compress_return) {
        auto &memory = static_cast<psprecomp::Runtime &>(rt).memory();
        const auto size = ctx.gpr[5];
        const auto source = ctx.gpr[4];
        if ((size == 0x88 || size == 0xe8) && memory.contains(source, size)) {
            std::array<std::uint8_t, 0xe8> bytes{};
            auto record = std::span(bytes).first(size);
            memory.copy_out(source, record);
            // Only a client sends its record as 0x81.
            if (stamp(record.subspan(kTag), edition, match_rules::outgoing(false))) {
                memory.copy_in(scratch, record);
                ctx.set_gpr(4, scratch);
            }
        }
    }
    original_compress(rt, ctx);
}

inline void publish(psprecomp::CorpusRuntime &rt, psprecomp::AllegrexContext &ctx) {
    if (sites.publish_return && ctx.gpr[31] == sites.publish_return && ctx.gpr[5] == 0x111 && ctx.gpr[6] == 3) {
        auto &memory = static_cast<psprecomp::Runtime &>(rt).memory();
        const auto saved_ra = ctx.gpr[29] + sites.publish_saved_ra;
        const auto source = ctx.gpr[7];
        if (memory.contains(saved_ra, 4) && memory.load32(saved_ra) == sites.local_publish_return &&
            memory.contains(source, 3)) {
            std::array<std::uint8_t, 3> fields{};
            memory.copy_out(source, fields);
            // Only the host publishes its own record (PO US 1.02 n01 +0x87B0,
            // past the hosting check); a client sends it as 0x81.
            if (stamp(fields, edition, match_rules::outgoing(true), kHostMagic)) {
                memory.copy_in(scratch + 0x100, fields);
                ctx.set_gpr(7, scratch + 0x100);
            }
        }
    }
    original_publish(rt, ctx);
}

inline void apply(psprecomp::CorpusRuntime &rt, psprecomp::AllegrexContext &ctx) {
    if (sites.apply_return && ctx.gpr[31] == sites.apply_return) {
        auto &memory = static_cast<psprecomp::Runtime &>(rt).memory();
        const auto source = ctx.gpr[sites.apply_record_register];
        // The stage has published or checked the original record before
        // applying this match copy. Only its type and the temporary tag change.
        if (memory.contains(source, 0x24) && stamped(memory.load8(source + kTag))) {
            std::array<std::uint8_t, 0x24> record{};
            memory.copy_out(source, record);
            const bool host = record[kTag] == kHostMagic;
            const std::uint8_t flags = record[kTag + 1] & ~kEdition;
            if (translate(record, edition)) {
                match_rules::received(host, flags);
                memory.copy_in(source + kType, std::span(record).subspan(kType, 4));
                memory.store8(source + kTag, 0);
                memory.store8(source + kTag + 1, 0);
            }
        }
    }
    original_lookup(rt, ctx);
}

inline void module_ready(psprecomp::Runtime &runtime, std::string_view name, std::uint32_t base,
                         std::span<const std::uint8_t> code) {
    if (name != "mgp_stage") return;
    sites = {};
    edition = mpo_release_from_disc(portablekit::game().disc_id);
    const auto found =
        edition == MPO_RELEASE_UNKNOWN ? std::nullopt : find_sites(base, code, edition >= MPO_POP_US);
    match_rules::stage(found.has_value());
    if (!found) return;

    using Function = psprecomp::Runtime::RecompiledFunction;
    const auto original = [&](std::uint32_t address, Function hook, Function previous) {
        const auto live = runtime.registered_function(address);
        return live == hook ? previous : live;
    };
    const auto compressor = original(found->compress, &compress, original_compress);
    const auto copier = original(found->publish, &publish, original_publish);
    const auto lookup = original(found->lookup, &apply, original_lookup);
    if (!compressor || !copier || !lookup) return;
    if (!scratch) {
        const auto *block = portablekit::kernel().find_block(
            portablekit::kernel().allocate_block("Match soldier copy", 1, 0x200, 0));
        if (!block) return;
        scratch = block->address;
    }
    original_compress = compressor;
    original_publish = copier;
    original_lookup = lookup;
    runtime.register_function(found->compress, &compress, "mgs_match_soldier_send");
    runtime.register_function(found->publish, &publish, "mgs_match_soldier_publish");
    runtime.register_function(found->lookup, &apply, "mgs_match_soldier_apply");
    sites = *found;
}

} // namespace mgs::match_soldiers
