#pragma once

// Extras in online games. Each native client stamps its soldier record as it
// goes out (match_soldiers.hpp): the edition in the low three bits of the
// stamp's second byte, the extras the player has on above them. A host with
// "Stock rules in my games" sends kStock instead, and every native player in
// its game then plays without extras. Only the host's own record leaves
// through the stage's publish path (a client's goes out as object 0x81), so
// no other player can set kStock. Players on a PSP or in PPSSPP have no
// extras and ignore the bits.

#include "install/user_data.hpp"
#include "profile.hpp"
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
inline bool host_stock = false;             // the host's stamp asked for stock rules
inline std::uint8_t others = 0u;            // extras on other players' stamps in this game
inline bool (*crouchwalking)() = nullptr;   // PO's, while it is on
inline std::uint8_t (*extras)() = nullptr;  // this player's; unset, none
inline bool mouse_turned = false;
inline std::chrono::steady_clock::time_point mouse_turned_at{};

inline bool stock() { return host_stock || (hosting && stock_setting); }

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
// otherwise the extras in use, none under the host's stock rules.
inline std::uint8_t outgoing(bool host) {
    hosting = host;
    if (host && stock_setting) return kStock;
    return stock() || !extras ? 0u : extras();
}

inline void received(std::uint8_t flags) {
    if ((flags & kStock) && !host_stock) {
        host_stock = true;
        std::cout << "[match] the host plays by stock rules: extras off" << std::endl;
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
        hosting = host_stock = false;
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
        info_row("This game", !stock() ? "Extras allowed" : hosting ? "Stock rules, yours" : "Stock rules, the host's");
        info_row("Other players' extras", others ? names(others) : "None seen");
    }
#endif
}

} // namespace mgs::match_rules
