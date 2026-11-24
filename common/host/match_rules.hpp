#pragma once

// Extras in online games. Each native client stamps its soldier record as it
// goes out (match_soldiers.hpp): the edition in the low three bits of the
// stamp's second byte, the extras the player has on above them. Only the
// host's own record leaves through the stage's publish path (a client's goes
// out as object 0x81), and that stamp has a magic of its own. A host with
// "Stock rules in my games" sends kStock instead of its extras. Native
// players play without extras unless the host's stamp allows them, so a game
// hosted on a PSP or in PPSSPP, which cannot say, is played by stock rules.

#include "install/user_data.hpp"
#include "profile.hpp"
#include "psprecomp/runtime.hpp"
#include "settings/settings.hpp"

#if defined(PORTABLEKIT_HAS_RENDERER)
#include "ui/widgets.hpp"
#endif

#include <chrono>
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <utility>

namespace mgs::match_rules {

constexpr std::uint8_t kCrouchwalk = 0x08u, kWideView = 0x10u, kFarDetail = 0x20u, kMouseCamera = 0x40u,
                       kExtras = 0x78u, kStock = 0x80u;

inline bool stock_setting = false;          // Network > Stock rules in my games
inline bool in_game = false;                // a match stage with the record hooks is loaded
inline bool hosting = false;                // this player's record went out as the host's
inline bool host_allows = false;            // a native host's stamp allowed extras
inline std::uint8_t others = 0u;            // extras on other players' stamps in this game
inline bool (*crouchwalking)() = nullptr;   // PO's, while it is on
inline std::uint8_t (*extras)() = nullptr;  // this player's; unset, none
inline bool mouse_turned = false;
inline std::chrono::steady_clock::time_point mouse_turned_at{};

// In a match, stock unless this port's host allows extras: a host on a PSP
// or in PPSSPP cannot say so, and nobody knows yet before the records meet.
inline bool stock() { return hosting ? stock_setting : in_game && !host_allows; }

// The mouse turned the camera directly; it counts as an extra for ten minutes.
inline void mouse_turn() {
    mouse_turned = true;
    mouse_turned_at = std::chrono::steady_clock::now();
}

inline std::uint8_t own_extras() {
    const auto &s = portablekit::settings::current();
    std::uint8_t flags = 0u;
    if (crouchwalking && crouchwalking()) flags |= kCrouchwalk;
    if (portablekit::game().adjustable_fov && s.fov_percent > 100u) flags |= kWideView;
    if (portablekit::game().adjustable_detail_distance && s.detail_distance_percent > 100u) flags |= kFarDetail;
    if (mouse_turned && std::chrono::steady_clock::now() - mouse_turned_at < std::chrono::minutes(10))
        flags |= kMouseCamera;
    return flags;
}

inline std::string names(std::uint8_t flags) {
    constexpr std::pair<std::uint8_t, const char *> kNames[]{{kCrouchwalk, "crouchwalking"},
                                                             {kWideView, "wider field of view"},
                                                             {kFarDetail, "longer detail distance"},
                                                             {kMouseCamera, "mouse camera"}};
    std::string text;
    for (const auto &[bit, name] : kNames)
        if (flags & bit) text += (text.empty() ? "" : ", ") + std::string(name);
    return text;
}

// The bits this player's stamp carries: kStock from a host with stock rules,
// otherwise the extras the player has on.
inline std::uint8_t outgoing(bool host) {
    hosting = host;
    if (host && stock_setting) return kStock;
    return extras ? extras() : 0u;
}

// A stamp from another player; `host` when it came on the host's record.
inline void received(bool host, std::uint8_t flags) {
    if (host && host_allows == ((flags & kStock) != 0)) {
        host_allows = !(flags & kStock);
        std::cout << "[match] the host " << (host_allows ? "allows extras" : "plays by stock rules") << std::endl;
    }
    if (const std::uint8_t added = flags & kExtras & ~others) {
        others |= added;
        std::cout << "[match] another player has " << names(added) << std::endl;
    }
}

// A stage loaded. Match stages follow each other within one game; any other
// (the lobby, a mission) ends it.
inline void stage(bool match) {
    in_game = match;
    if (!match) {
        hosting = host_allows = false;
        others = 0u;
    }
}

inline void save(bool value) {
    stock_setting = value;
    try {
        const auto root = portablekit::install::user_data_directory();
        auto entries = portablekit::install::read_settings_file(root);
        entries["online.stock_rules"] = value ? "1" : "0";
        portablekit::install::write_settings_file(root, entries);
    } catch (const std::exception &error) {
        std::cerr << "[match] cannot save setting: " << error.what() << std::endl;
    }
}

inline void install(bool (*crouch)() = nullptr) {
    crouchwalking = crouch;
    extras = &own_extras;
    try {
        const auto entries = portablekit::install::read_settings_file(portablekit::install::user_data_directory());
        const auto found = entries.find("online.stock_rules");
        stock_setting = found != entries.end() && found->second == "1";
    } catch (const std::exception &) {
    }
}

inline void reset() { save(false); }

// The lobby's message cipher: Blowfish over a message's payload, padded with
// zeros to whole blocks (a1 the message, a2 0 to encrypt). The same routine in
// all six builds, 0x5E4 after the u32 appender. A host's create-game message
// (4310: 310 bytes, 4b10: 315) gets two more in that padding, kRoomMagic and
// its rules: kStock, or the extras it has on. Our server tags rooms that allow
// extras; a server that ignores the padding sees the same length.
constexpr std::uint8_t kRoomMagic = 0xe9u;
inline psprecomp::Runtime::RecompiledFunction original_cipher = nullptr;

inline void cipher(psprecomp::CorpusRuntime &rt, psprecomp::AllegrexContext &ctx) {
    auto &memory = static_cast<psprecomp::Runtime &>(rt).memory();
    const std::uint32_t message = ctx.gpr[5];
    if (ctx.gpr[6] == 0u && memory.contains(message, 0x440u)) {
        const std::uint32_t command = memory.load32(message), length = memory.load32(message + 4u);
        if ((command == 0x4310u && length == 310u) || (command == 0x4b10u && length == 315u)) {
            memory.store8(message + 0x24u + length, kRoomMagic);
            memory.store8(message + 0x25u + length, stock_setting ? kStock : extras ? extras() : 0u);
            memory.store32(message + 4u, length + 2u);
        }
    }
    original_cipher(rt, ctx);
}

inline void install_cipher(psprecomp::Runtime &runtime, std::uint32_t address) {
    auto &memory = runtime.memory();
    const auto original = runtime.registered_function(address);
    if (!memory.contains(address, 8u) || memory.load32(address) != 0x27bdfbd0u ||
        memory.load32(address + 4u) != 0x2cc20002u || !original || original == &cipher) {
        std::cout << "[match] lobby cipher not found; hosted rooms carry no rules" << std::endl;
        return;
    }
    original_cipher = original;
    runtime.register_function(address, &cipher, "mgs_lobby_cipher");
}

inline void draw() {
#if defined(PORTABLEKIT_HAS_RENDERER)
    using namespace portablekit::ui;
    section("Online games");
    if (toggle_row("Stock rules in my games", stock_setting,
                   {false, {}, "When you host, players of this port play your game without their extras: "
                               "crouchwalking, a field of view or detail distance above 100%, and the mouse "
                               "turning the camera directly. Detail distance changes from the next map. "
                               "Players on a PSP or in PPSSPP have none of them."}))
        save(!stock_setting);
    if (in_game) {
        info_row("This game", hosting       ? (stock_setting ? "Stock rules, yours" : "Extras allowed, yours")
                              : host_allows ? "Extras allowed by the host"
                                            : "Stock rules: the host's, or a host without this port");
        if (!stock()) info_row("Other players' extras", others ? names(others) : "None seen");
    }
#endif
}

} // namespace mgs::match_rules
