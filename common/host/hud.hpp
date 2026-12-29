#pragma once

// The engine sorts 2D nodes by layer, then translates each command stream
// into a range in the GE list. Record those ranges while the nodes are live.
// By the time the GE executes, a node or its layout may already be gone.

#include "gpu/ge_state.hpp"
#include "psprecomp/runtime.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

namespace mgs::hud {

struct Addresses {
    std::uint32_t dispatch_return;  // after the command interpreter's jalr
    std::uint32_t handlers;         // table of command handlers
    std::uint32_t gu;               // pointer to the current GU list
};

struct Range {
    std::uint32_t first, past;
    unsigned order;
};

inline Addresses at;
inline psprecomp::Runtime::RecompiledFunction scissor, finish;
inline std::vector<Range> ranges;
inline std::uint32_t owner, first, list_base;
inline bool wide, drawn;

inline void begin_frame(float aspect) {
    // The game can flip several times between writing a list and submitting
    // it. Keep the ranges until the GE uses them or a new list replaces them.
    wide = aspect > (480.0f / 272.0f) * 1.01f;
    if (!wide || drawn) ranges.clear();
    drawn = false;
    owner = 0u;
}

// In all six executables the interpreter saves the loop's s0 (the node)
// at sp+0. Only its first scissor starts a group. Later ones clip its parts.
inline void on_scissor(psprecomp::CorpusRuntime &rt, psprecomp::AllegrexContext &ctx) {
    if (wide && ctx.gpr[31] == at.dispatch_return) {
        const auto &memory = static_cast<psprecomp::Runtime &>(rt).memory();
        const auto node = memory.load32(ctx.gpr[29]);
        if (memory.contains(node, 0x30u) && ctx.gpr[4] == memory.load32(node + 0x2Cu)) {
            // The codec fade can be appended after a flip. The GU list's
            // start (+4) stays the same and its write cursor (+8) advances.
            const auto list = memory.load32(at.gu);
            const auto base = memory.canonical(memory.load32(list + 4u));
            first = memory.canonical(memory.load32(list + 8u));
            if (base != list_base || (!ranges.empty() && first <= ranges.back().first)) ranges.clear();
            list_base = base;
            owner = node;
        }
    }
    scissor(rt, ctx);
}

inline void on_finish(psprecomp::CorpusRuntime &rt, psprecomp::AllegrexContext &ctx) {
    if (owner && ctx.gpr[31] == at.dispatch_return) {
        const auto &memory = static_cast<psprecomp::Runtime &>(rt).memory();
        if (memory.load32(ctx.gpr[29]) == owner) {
            const unsigned order = memory.load16(owner + 0xAu);
            auto past = memory.canonical(memory.load32(memory.load32(at.gu) + 8u));
            // The radar's next node (A1) calls the sensor list directly.
            // Include its BASE and CALL so the rings and blips follow A0.
            const auto next = memory.load32(owner + 4u);
            if (order == 0xA0u && memory.contains(next, 0x2Cu) && memory.load16(next + 0xAu) == 0xA1u &&
                memory.load32(next + 0x28u) != 0u)
                past += 8u;
            if (first < past) ranges.push_back({first, past, order});
            owner = 0u;
        }
    }
    finish(rt, ctx);
}

inline void install(psprecomp::Runtime &runtime, Addresses addresses) {
    at = addresses;
    const auto start = runtime.memory().load32(at.handlers + 4u * 0x0Cu);
    const auto end = runtime.memory().load32(at.handlers + 4u * 0x21u);
    const auto a = runtime.registered_function(start), b = runtime.registered_function(end);
    if (!a || !b || a == &on_scissor || b == &on_finish) return;
    scissor = a;
    finish = b;
    runtime.register_function(start, &on_scissor, "mgs_hud_scissor");
    runtime.register_function(end, &on_finish, "mgs_hud_finish");
}

inline unsigned layer(const portablekit::gpu::DrawCall &call) {
    for (const auto &range : ranges) {
        if ((call.command_address >= range.first && call.command_address < range.past) ||
            (call.caller_address >= range.first && call.caller_address < range.past)) {
            drawn = true;
            return range.order;
        }
    }
    return 0u;
}

inline bool dimmer(const portablekit::gpu::DrawCall &call) {
    if (call.primitive != portablekit::gpu::PrimitiveType::Sprites || call.texture.enabled || call.vertices.size() != 2u)
        return false;
    const auto &a = call.vertices[0].position;
    const auto &b = call.vertices[1].position;
    return std::min(a[0], b[0]) == 0.0f && std::max(a[0], b[0]) == 480.0f &&
           std::min(a[1], b[1]) == 0.0f && std::max(a[1], b[1]) == 272.0f;
}

inline std::optional<float> overlay_anchor(const portablekit::gpu::DrawCall &call, const psprecomp::GuestMemory &) {
    switch (layer(call)) {
    case 0xBBu:  // The pause hatch and dimmer cover the view. Only the map backing fits.
        if (call.texture.enabled) return std::nullopt;
        [[fallthrough]];
    case 0xE2u:  // Equipment windows and selector, including its full-screen dimmer.
    case 0xECu:  // Mission Failed menu, black backdrop and defeat flash.
    case 0xF8u:  // Mission confirmation and its shade.
        if (dimmer(call)) return std::nullopt;
        [[fallthrough]];
    case 0x7Fu:  // Incoming CALL, including its full-width band.
    case 0xE4u:  // Message box and portrait.
    case 0xA0u:  // Radar and sensor.
    case 0xAAu:  // Life and stamina, including the boss.
    case 0xBCu:  // Clipped map tiles.
    case 0xBDu:  // Pause menu, map markers and footer.
    case 0xBEu:  // Map help, controls and options.
    case 0xDCu:  // Alternate gauge order.
    case 0xE0u:  // Names and captions, drawn separately from the panels.
    case 0xFBu:  // Speech subtitles and their outline.
    case 0xFCu:  // Dialogue text and outline inside the E4 message box.
    case 0xFEu:  // PO+ stage title above the fade.
        return 240.0f;
    default:
        return std::nullopt;
    }
}

} // namespace mgs::hud
