#pragma once

// Game > Rumble (off by default): the controller vibrates when the player is
// hit and when a CQC throw starts. Both are actor messages to the controlled
// player, seen in PO+ US 1.01: 0x80003 for each soldier's shot that hit, and
// 0x15 with the CQC pair's id when a throw starts (0x15 with 0 ends it). The
// engine's message call (handle low and high words, message, argument; PO+ US
// 0x428E8, PO US 0x3ADB4) finds the actor from the handle (its low word
// shifted left by 4) and runs the actor's message table; the wrap compares
// that actor with the controlled player first. The messages' meaning in PO
// is assumed from PO+, whose engine call is the same.
//
// SDL's gamepad calls may come from any thread. Under the joystick lock every
// open gamepad rumbles, so a gamepad closed meanwhile is never touched.

#include "install/user_data.hpp"
#include "portablekit/hle_extension.hpp"
#include "psprecomp/runtime.hpp"

#if defined(PORTABLEKIT_HAS_RENDERER)
#include "ui/widgets.hpp"

#include <SDL3/SDL.h>
#endif

#include <cstdint>
#include <exception>
#include <iostream>

namespace mgs::rumble {

struct Addresses {
    std::uint32_t message;  // (handle low, handle high, message, argument): an actor message
    std::uint32_t player;   // pointer to the controlled player's actor
};

inline constexpr std::uint32_t kHit = 0x80003u, kThrow = 0x15u;

inline Addresses at{};
inline psprecomp::Runtime::RecompiledFunction original = nullptr;
inline bool enabled = false;
inline bool loaded = false;

inline void load() {
    if (loaded) return;
    loaded = true;
    try {
        const auto entries = portablekit::install::read_settings_file(portablekit::install::user_data_directory());
        if (const auto found = entries.find("input.rumble"); found != entries.end()) enabled = found->second == "1";
    } catch (const std::exception &) {
    }
    // <prefix>_RUMBLE=1 or 0 decides for one run.
    if (const char *text = portablekit::hle_extension::env("RUMBLE"); text && (*text == '0' || *text == '1'))
        enabled = *text == '1';
}

inline void save() {
    try {
        const auto root = portablekit::install::user_data_directory();
        auto entries = portablekit::install::read_settings_file(root);
        entries["input.rumble"] = enabled ? "1" : "0";
        portablekit::install::write_settings_file(root, entries);
    } catch (const std::exception &error) {
        std::cerr << "[rumble] cannot save setting: " << error.what() << std::endl;
    }
}

inline void play([[maybe_unused]] std::uint16_t low, [[maybe_unused]] std::uint16_t high,
                 [[maybe_unused]] std::uint32_t milliseconds) {
#if defined(PORTABLEKIT_HAS_RENDERER)
    SDL_LockJoysticks();
    int count = 0;
    if (SDL_JoystickID *ids = SDL_GetGamepads(&count)) {
        for (int i = 0; i < count; ++i)
            if (SDL_Gamepad *pad = SDL_GetGamepadFromID(ids[i])) SDL_RumbleGamepad(pad, low, high, milliseconds);
        SDL_free(ids);
    }
    SDL_UnlockJoysticks();
#endif
}

inline void on_message(psprecomp::CorpusRuntime &rt, psprecomp::AllegrexContext &ctx) {
    if (enabled) {
        const std::uint32_t actor = ctx.gpr[4] << 4;
        if (actor != 0u && actor == static_cast<psprecomp::Runtime &>(rt).memory().load32(at.player)) {
            if (ctx.gpr[6] == kHit) play(0x9000u, 0xC000u, 220u);
            else if (ctx.gpr[6] == kThrow && ctx.gpr[7] != 0u) play(0x4000u, 0x2000u, 120u);
        }
    }
    original(rt, ctx);
}

inline void install(psprecomp::Runtime &runtime, const Addresses &addresses) {
    load();
    at = addresses;
    const psprecomp::Runtime::RecompiledFunction found = runtime.registered_function(at.message);
    if (found == nullptr || found == &on_message) return;
    original = found;
    runtime.register_function(at.message, &on_message, "mgs_rumble_message");
    std::cout << "[rumble] actor messages at 0x" << std::hex << at.message << std::dec << (enabled ? ", on" : ", off")
              << std::endl;
}

inline void reset() {
    enabled = false;
    save();
}

inline void draw() {
#if defined(PORTABLEKIT_HAS_RENDERER)
    load();
    if (portablekit::ui::toggle_row(
            "Rumble", enabled,
            {false, "", "The controller vibrates when Snake is hit and when a CQC throw starts."})) {
        enabled = !enabled;
        save();
    }
#endif
}

} // namespace mgs::rumble
