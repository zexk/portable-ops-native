#pragma once

// Game > Cyber-Survival. Cyber-Survival fights no one live: the server pits
// deployed teams against each other and reports later. With "Local" on (the
// default) the port's own server (server/mpo_server.c, built in) runs inside
// the game on 127.0.0.1 and CYBER-SURVIVAL+ goes there, while the other online
// modes keep the online server. Any login opens or makes its local account
// and teams fight patrols: a PO+ win brings a volunteer, and PO can take
// downed patrol soldiers prisoner. "Battles at once" has a deployment fight
// its four battles as soon as it is sent. With "Local" off, the online
// server runs Cyber-Survival as before.

#include "install/user_data.hpp"
#include "presence.hpp"

#if defined(PORTABLEKIT_HAS_RENDERER)
#include "ui/widgets.hpp"
#endif

#include <atomic>
#include <exception>
#include <iostream>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

extern "C" int mpo_local_open(const char *dir, const char *game, unsigned short *web_port);
extern "C" void mpo_local_serve(void);

namespace mgs::cyber_local {

inline std::atomic<bool> enabled{true};
inline std::atomic<bool> instant{false};

// "127.0.0.1:<web port>" once the local server runs, empty if it cannot start.
inline const std::string &server() {
    static std::string endpoint;
    static std::once_flag started;
    std::call_once(started, [] {
        const auto data = portablekit::install::user_data_directory();
        const std::string dir = (data / "cyber-survival").string();
        const std::string game = (data / portablekit::install::kExecutableFile).string();
        unsigned short port = 0;
        if (mpo_local_open(dir.c_str(), game.c_str(), &port) != 0) {
            std::cerr << "[cyber] the local server cannot start; Cyber-Survival uses the online server\n";
            return;
        }
        endpoint = "127.0.0.1:" + std::to_string(port);
        std::thread(mpo_local_serve).detach();
        std::cout << "[cyber] local Cyber-Survival on " << endpoint << std::endl;
    });
    return endpoint;
}

// The local server's endpoint while a Cyber-Survival stage asks, else empty.
inline std::string route() {
    const std::string_view stage = presence::state.stage;
    if (!enabled || (stage != "cyberval2" && stage != "r_netcv")) return {};
    return server();
}

inline void save() {
    try {
        const auto root = portablekit::install::user_data_directory();
        auto entries = portablekit::install::read_settings_file(root);
        entries["game.cyber_local"] = enabled ? "1" : "0";
        entries["game.cyber_instant"] = instant ? "1" : "0";
        portablekit::install::write_settings_file(root, entries);
    } catch (const std::exception &error) {
        std::cerr << "[cyber] cannot save settings: " << error.what() << std::endl;
    }
}

inline void install() {
    try {
        const auto entries = portablekit::install::read_settings_file(portablekit::install::user_data_directory());
        if (const auto found = entries.find("game.cyber_local"); found != entries.end()) enabled = found->second == "1";
        if (const auto found = entries.find("game.cyber_instant"); found != entries.end())
            instant = found->second == "1";
    } catch (const std::exception &) {
    }
}

inline void reset() {
    enabled = true;
    instant = false;
    save();
}

inline void draw() {
#if defined(PORTABLEKIT_HAS_RENDERER)
    using namespace portablekit::ui;
    section("Cyber-Survival");
    if (toggle_row("Local", enabled,
                   {false, {}, "Runs Cyber-Survival on this computer: any login works and teams fight patrols. "
                               "Off: the online server runs it."})) {
        enabled = !enabled;
        save();
    }
    if (toggle_row("Battles at once", instant,
                   {!enabled, !enabled ? "Needs Local" : "",
                    "A team sent out fights all four battles at once, so its results can be collected "
                    "right away."})) {
        instant = !instant;
        save();
    }
#endif
}

} // namespace mgs::cyber_local
