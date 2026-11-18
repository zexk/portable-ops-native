#pragma once

// Game > e-AMUSEMENT access points (PO+ JP ULJM-05261 1.03): the Japanese
// release's ACCESS POINT SCAN recognises six Konami e-AMUSEMENT networks
// (arcade access points) and gives special soldiers for them: character
// types 129 and 130, the Japanese release's own, for four of them, and type
// 1 by another branch for the other two. The US and
// EU releases do not look for them (docs: network.md, Access point scan).
// With the toggle on, every scan finds one of the six at full signal, the
// next one each time: the game skips the network of its last scan, so a
// fixed set would only ever alternate between two.

#include "install/user_data.hpp"
#include "platform/wifi_scan.hpp"

#if defined(PORTABLEKIT_HAS_RENDERER)
#include "ui/widgets.hpp"
#endif

#include <array>
#include <atomic>
#include <cstdint>
#include <exception>
#include <iostream>
#include <string_view>
#include <vector>

namespace mgs::eamusement {

// Decoded from apscan 0x3C2A0 (each character stored plus the entry's
// second byte).
inline constexpr std::array<std::string_view, 6> kNetworks{
    "eamu_4UGF959JN8CNTQMB6QL", "eamu_5RHZ3ERTEPEYFBNPUJS", "eamu_8YWFBNPLJSCXCQ5UUQU",
    "eamu_7XEFAWVMGGW3YADKMYN", "eamu_62J7BPNUP3HBVCMB9BN", "eamu_9M34PUPZJF4C6XWP3PR"};

inline std::atomic<bool> on{false};
inline std::atomic<unsigned> next{0};

inline std::vector<portablekit::platform::AccessPoint> extras() {
    if (!on) return {};
    const unsigned i = next++ % kNetworks.size();
    portablekit::platform::AccessPoint ap;
    ap.bssid = {0x02, 0xEA, 0x00, 0x00, 0x00, static_cast<std::uint8_t>(i + 1)};  // locally administered
    ap.ssid = std::string(kNetworks[i]);
    ap.channel = 1;
    ap.signal = 100;
    std::cout << "[eamusement] scan finds " << ap.ssid << std::endl;
    return {ap};
}

inline void save() {
    try {
        const auto root = portablekit::install::user_data_directory();
        auto entries = portablekit::install::read_settings_file(root);
        entries["game.eamusement"] = on ? "1" : "0";
        portablekit::install::write_settings_file(root, entries);
    } catch (const std::exception &error) {
        std::cerr << "[eamusement] cannot save setting: " << error.what() << std::endl;
    }
}

inline void install() {
    try {
        const auto entries = portablekit::install::read_settings_file(portablekit::install::user_data_directory());
        if (const auto found = entries.find("game.eamusement"); found != entries.end()) on = found->second == "1";
    } catch (const std::exception &) {
    }
    portablekit::platform::scan_extras = &extras;
}

inline void reset() {
    on = false;
    save();
}

inline void draw() {
#if defined(PORTABLEKIT_HAS_RENDERER)
    using namespace portablekit::ui;
    if (toggle_row("e-AMUSEMENT access points", on,
                   {false, {}, "ACCESS POINT SCAN finds one of the six Konami e-AMUSEMENT access points the game "
                               "looks for, a different one each scan. They give special soldiers."})) {
        on = !on;
        save();
    }
#endif
}
} // namespace mgs::eamusement
