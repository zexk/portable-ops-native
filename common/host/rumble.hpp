#pragma once

// Game > Rumble (off by default): the controller vibrates when the player
// loses life, harder the more is lost, pulses with each of the player's
// shots, and vibrates when a CQC throw starts.
//
// Life: the controlled player's actor keeps its life and maximum as signed
// halfwords at at.life and at.life + 2 (PO 0xBC0, PO+ 0xBEC, every release).
// frame() reads them once per game frame and rumbles on a fall, so shots,
// explosions and blows all count. A new actor or a new maximum starts over
// without rumbling.
//
// Shots: the engine's round use (PO US 0x8E090, PO+ US 0x988CC) takes a
// round from the weapon's magazine and copies the rounds left into the
// control settings, 4 bytes after the equipped weapon's id (PO +0x770, PO+
// +0x7DC, every release), which equipping sets and unequipping zeroes; the
// HUD shows that count. frame() pulses when it falls under the same weapon,
// so a reload or a weapon change does not.
//
// Throw: an actor message to the controlled player, seen in PO+ US 1.01: 0x15
// with the CQC pair's id when a throw starts (0x15 with 0 ends it). The
// engine's message call (handle low and high words, message, argument; PO+ US
// 0x428E8, PO US 0x3ADB4) finds the actor from the handle (its low word
// shifted left by 4) and runs the actor's message table; the wrap compares
// that actor with the controlled player first. The message's meaning in PO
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

#include <algorithm>
#include <cstdint>
#include <exception>
#include <iostream>

namespace mgs::rumble {

struct Addresses {
    std::uint32_t message;  // (handle low, handle high, message, argument): an actor message
    std::uint32_t player;   // pointer to the controlled player's actor
    std::uint32_t life;     // the actor's life; its maximum follows
    std::uint32_t settings; // pointer to the control settings
    std::uint32_t weapon;   // their equipped weapon id; the rounds loaded follow 4 bytes on
};

inline constexpr std::uint32_t kThrow = 0x15u;

inline Addresses at{};
inline psprecomp::Runtime::RecompiledFunction original = nullptr;
inline bool enabled = false;
inline bool loaded = false;

struct Seen {
    std::uint32_t player = 0u;
    int life = 0, max = 0;
    std::uint16_t weapon = 0u, loaded = 0u;
};
inline Seen seen{};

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
            if (ctx.gpr[6] == kThrow && ctx.gpr[7] != 0u) play(0x4000u, 0x2000u, 120u);
        }
    }
    original(rt, ctx);
}

// Once per game frame (camera_frame). A quarter of the maximum or more lost
// at once rumbles at full strength; a hit in the same frame as a shot wins.
inline void frame(psprecomp::Runtime &runtime) {
    auto &memory = runtime.memory();
    const std::uint32_t settings = at.settings != 0u ? memory.load32(at.settings) : 0u;
    if (settings != 0u && memory.contains(settings + at.weapon, 6u)) {
        const std::uint16_t weapon = memory.load16(settings + at.weapon);
        const std::uint16_t loaded = memory.load16(settings + at.weapon + 4u);
        if (enabled && weapon != 0u && weapon == seen.weapon && loaded < seen.loaded) play(0x3000u, 0x9000u, 70u);
        seen.weapon = weapon;
        seen.loaded = loaded;
    }
    const std::uint32_t player = at.player != 0u ? memory.load32(at.player) : 0u;
    if (player == 0u || !memory.contains(player + at.life, 4u)) {
        seen.player = 0u;
        return;
    }
    const int life = static_cast<std::int16_t>(memory.load16(player + at.life));
    const int max = static_cast<std::int16_t>(memory.load16(player + at.life + 2u));
    if (enabled && player == seen.player && max == seen.max && max > 0 && life < seen.life) {
        const float share = std::min(1.0f, 4.0f * static_cast<float>(seen.life - life) / static_cast<float>(max));
        play(static_cast<std::uint16_t>(0x4000 + share * 0xBFFF), static_cast<std::uint16_t>(0x8000 + share * 0x7FFF),
             static_cast<std::uint32_t>(150.0f + share * 250.0f));
    }
    seen.player = player;
    seen.life = life;
    seen.max = max;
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
            {false, "", "The controller vibrates when you lose life, harder the more you lose, pulses with each of your shots, and vibrates when a CQC throw starts."})) {
        enabled = !enabled;
        save();
    }
#endif
}

} // namespace mgs::rumble
