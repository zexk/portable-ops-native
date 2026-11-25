#pragma once

// What the player is doing, for anything that wants to show it (rich
// presence): the stage the engine was last asked to load, and a name for it.
// This is the local state only; nothing here talks to another program.
//
// The engine's stage request (PO 1.02 0x39A20, PO+ US 0x41498, EU 0x41FDC,
// JP 0x41430) takes the stage's directory name in a0. A request is not proof
// that the stage came up, so this is "loading or in", never "playing".
//
// Area names: every scenario carries one table of twenty in this order, the
// one the save list prints a save's place from. That entry N names stage
// st<N+1> is inferred, not traced: the eight names the twelve online maps
// carry are exactly entries 1, 2, 3, 5, 9, 12, 14 and 18, and n01, n02, n03,
// n05, n09, n12, n14 and n18 all exist. One area checked in game (PO NA 1.02):
// st01t2 is the Communications Base on the map.

#include "guest_wrap.hpp"
#include "profile.hpp"
#include "portablekit/hle_extension.hpp"
#include "psprecomp/runtime.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>

namespace mgs::presence {

inline constexpr std::array<std::string_view, 20> kAreas{
    "Communications Base", "Soviet Patrol Base", "Supply Depot",     "Prison",       "Town",
    "Western Wilderness",  "Rail Bridge",        "Research Lab",     "Hospital",     "Plant",
    "Warhead Storage",     "Security Base",      "Ravine",           "Harbor",       "Guest House",
    "Airport",             "Power Substation",   "Silo Entrance",    "Silo Complex", "Launch Control Room",
};

// Story stages (st05, st0501, st07tn, st10_boss), Infinity Mission or
// online maps (n05). Menus and unknown stages have no area.
constexpr std::string_view area(std::string_view stage) {
    if (stage.starts_with("trneko")) {
        // Each trnekoAAVV uses trstAA.geom. Variants run from 00 to 04.
        if (stage.size() != 10 || stage[8] != '0' || stage[9] < '0' || stage[9] > '4') return {};
        stage.remove_prefix(6);
    } else if (stage.starts_with("st")) {
        stage.remove_prefix(2);
    } else if (stage.starts_with("n")) {
        stage.remove_prefix(1);
    } else {
        return {};
    }
    if (stage.size() < 2) return {};
    unsigned number = 0;
    for (const char c : stage.substr(0, 2)) {
        if (c < '0' || c > '9') return {};
        number = number * 10u + static_cast<unsigned>(c - '0');
    }
    return number >= 1u && number <= kAreas.size() ? kAreas[number - 1u] : std::string_view{};
}
constexpr bool online(std::string_view stage) { return stage.starts_with("n") && !area(stage).empty(); }

struct State {
    std::string stage;  // the directory name last requested, or empty
    std::uint64_t changes{};
};
inline State state;
// Called on the guest thread with each newly requested stage (discord.hpp).
inline void (*on_stage)(std::string_view stage) = nullptr;
inline psprecomp::Runtime::RecompiledFunction original_request = nullptr;
inline std::uint32_t request_address = 0;

inline std::string_view redirect_target(std::string_view name, std::string_view rule) {
    // Several rules, comma-separated: the first for this stage applies.
    if (const auto comma = rule.find(','); comma != std::string_view::npos) {
        const auto first = redirect_target(name, rule.substr(0, comma));
        return !first.empty() ? first : redirect_target(name, rule.substr(comma + 1));
    }
    const auto equals = rule.find('=');
    if (equals == std::string_view::npos || rule.substr(0, equals) != name) return {};
    const auto target = rule.substr(equals + 1);
    if (target.empty() || target.size() > 31 || target == name) return {};
    for (const char c : target)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_')) return {};
    return target;
}

inline void request(psprecomp::CorpusRuntime &runtime, psprecomp::AllegrexContext &ctx) {
    // Bounded: stage names are at most a dozen characters.
    auto &memory = static_cast<psprecomp::Runtime &>(runtime).memory();
    std::string name = memory.read_c_string(ctx.gpr[4], 32u);
    // <prefix>_STAGE_REDIRECT=from=to[,from=to...] (research only): the
    // request for stage `from` loads `to`. Longer names use a temporary guest stack buffer:
    // PO 1.02's 0x39A20 copies the name into its loader before returning.
    // The stage starts with whatever state the game has, not a mission's.
    if (const char *redirect = portablekit::env("STAGE_REDIRECT")) {
        const auto target = redirect_target(name, redirect);
        if (!target.empty()) {
            if (target.size() > name.size()) {
                const auto saved = ctx;
                const auto stack = ctx.gpr[29] - 32u;
                if (ctx.gpr[29] < 32u || !memory.contains(stack, 32u)) {
                    std::cerr << "[presence] redirect has no guest stack space" << std::endl;
                } else {
                    for (std::size_t i = 0; i <= target.size(); ++i)
                        memory.store8(stack + std::uint32_t(i), i == target.size() ? 0u : std::uint8_t(target[i]));
                    ctx.gpr[29] = stack;
                    std::cout << "[presence] stage request redirected to " << target << std::endl;
                    portablekit::hle_extension::call_guest(ctx, request_address, {stack},
                        [saved](auto &returned, std::uint32_t result) {
                            returned = saved;
                            returned.gpr[2] = result;
                            returned.pc = returned.gpr[31];
                        });
                    return;
                }
            } else {
                name = target;
                for (std::size_t i = 0; i <= name.size(); ++i)
                    memory.store8(ctx.gpr[4] + static_cast<std::uint32_t>(i), static_cast<std::uint8_t>(name.c_str()[i]));
                std::cout << "[presence] stage request redirected" << std::endl;
            }
        }
    }
    if (name != state.stage) {
        state.stage = std::move(name);
        ++state.changes;
        const std::string_view label = area(state.stage);
        std::cout << "[presence] stage " << state.stage;
        if (!label.empty()) std::cout << " (" << label << (online(state.stage) ? ", online" : "") << ')';
        std::cout << std::endl;
        if (on_stage) on_stage(state.stage);
    }
    original_request(runtime, ctx);
}

// The lobby's name, from the gate's server list (SOLID_SNAKE on SaveMGO and
// mpo-server). The list reader (PO's 2003, PO+'s 2803; PO US 1.02 0x1B6788,
// PO+ US 1.01 0x135110) leaves the entries at *(connection + list), the count
// at +4 and the entries from +8, `stride` bytes each: name[16] at +8, type at
// +0x2E (4 a lobby). Only a list with one lobby names it.
struct Gate {
    std::uint32_t reader;  // (connection): reads one server list message
    std::uint32_t list;    // the connection's offset of the list pointer
    std::uint32_t stride;  // bytes per entry
};
inline Gate gate{};
inline GuestWrap gate_reader;
inline std::string lobby;

inline void read_gate_list(psprecomp::CorpusRuntime &rt, psprecomp::AllegrexContext &ctx) {
    const std::uint32_t connection = ctx.gpr[4];
    gate_reader.around(rt, ctx, [connection](psprecomp::Runtime &runtime, std::uint32_t) {
        auto &memory = runtime.memory();
        if (!memory.contains(connection + gate.list, 4u)) return;
        const std::uint32_t list = memory.load32(connection + gate.list);
        if (!memory.contains(list, 8u)) return;
        std::string name;
        unsigned lobbies = 0;
        for (std::uint32_t i = 0, count = std::min(memory.load32(list + 4u), 200u); i < count; ++i) {
            const std::uint32_t entry = list + 8u + i * gate.stride;
            if (!memory.contains(entry, gate.stride) || memory.load16(entry + 0x2Eu) != 4u) continue;
            name = memory.read_c_string(entry + 8u, 16u);
            ++lobbies;
        }
        if (lobbies != 1u) name.clear();
        if (name == lobby) return;
        lobby = std::move(name);
        std::cout << "[presence] lobby " << (lobby.empty() ? "unnamed" : lobby) << std::endl;
        if (on_stage) on_stage(state.stage);
    });
}

inline void install_gate(psprecomp::Runtime &runtime, const Gate &at) {
    gate = at;
    gate_reader.install(runtime, at.reader, &read_gate_list, "mgs_gate_list");
}

inline void install(psprecomp::Runtime &runtime, std::uint32_t stage_request) {
    const psprecomp::Runtime::RecompiledFunction original = runtime.registered_function(stage_request);
    if (original == nullptr || original == &request) return;
    original_request = original;
    request_address = stage_request;
    runtime.register_function(stage_request, &request, "mgs_stage_request");
}

} // namespace mgs::presence

static_assert(mgs::presence::area("st01") == "Communications Base" && mgs::presence::area("st0501") == "Town" &&
              mgs::presence::area("st10_boss") == "Plant" && mgs::presence::area("st20") == "Launch Control Room" &&
              mgs::presence::area("n18") == "Silo Entrance" && mgs::presence::online("n18") &&
              mgs::presence::area("title").empty() && mgs::presence::area("ntmenu2").empty() &&
              mgs::presence::area("st21").empty() && mgs::presence::area("st").empty());
