#pragma once

// Optional scan results for native recruitment. The game still runs its
// own procedures and rolls the recruits. Each scan presents a different
// network because the game skips the BSSID found on the previous scan.

#include "install/user_data.hpp"
#include "platform/wifi_scan.hpp"

#if defined(PORTABLEKIT_HAS_RENDERER)
#include "ui/widgets.hpp"
#endif

#include <array>
#include <cstdint>
#include <exception>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mgs::recruitment {

// PO JP 1.02, apscan GCL command 0x3852EE option 's'.
inline constexpr std::array<std::string_view, 8> kRetailNetworks{
    "BICCAMERA_0819", "YODOBASHI_4084", "UBOOK_8009", "WONDER_0900",
    "SAKURAYA_3908", "SOFMAP_2020", "JOSHIN_4040", "NESTAGE_7414"};

// PO+ JP 1.03, apscan 0x3C2A0 (each character stored plus the entry's second byte).
inline constexpr std::array<std::string_view, 6> kArcadeNetworks{
    "eamu_4UGF959JN8CNTQMB6QL", "eamu_5RHZ3ERTEPEYFBNPUJS", "eamu_8YWFBNPLJSCXCQ5UUQU",
    "eamu_7XEFAWVMGGW3YADKMYN", "eamu_62J7BPNUP3HBVCMB9BN", "eamu_9M34PUPZJF4C6XWP3PR"};

struct Campaign {
    const char *label;
    const char *setting;
    std::span<const std::string_view> networks;
};

inline constexpr Campaign kRetail{"Retail promotion access points", "game.retail_access_points", kRetailNetworks};
inline constexpr Campaign kArcade{"e-AMUSEMENT access points", "game.eamusement", kArcadeNetworks};

inline const Campaign *campaign{};
inline bool virtual_access_points{};
inline bool campaign_access_points{};
inline unsigned next_virtual{};
inline unsigned next_campaign{};

inline std::vector<portablekit::platform::AccessPoint> extras() {
    if (!campaign_access_points && !virtual_access_points) return {};
    portablekit::platform::AccessPoint ap;
    if (campaign_access_points) {
        const auto index = next_campaign++ % campaign->networks.size();
        ap.bssid = {0x02, 0xEA, 0x00, 0x00, 0x00, static_cast<std::uint8_t>(index + 1)};
        ap.ssid = campaign->networks[index];
    } else {
        const auto index = static_cast<std::uint16_t>(next_virtual++);
        ap.bssid = {0x02, 0x4D, 0x50, 0x4F, static_cast<std::uint8_t>(index >> 8), static_cast<std::uint8_t>(index)};
        ap.ssid = "PortableKit AP " + std::to_string(index + 1);
    }
    ap.channel = 1;
    ap.signal = 100;
    std::cout << "[recruitment] scan finds " << ap.ssid << std::endl;
    return {ap};
}

inline void save() {
    try {
        const auto root = portablekit::install::user_data_directory();
        auto entries = portablekit::install::read_settings_file(root);
        entries["game.virtual_access_points"] = virtual_access_points ? "1" : "0";
        if (campaign) entries[campaign->setting] = campaign_access_points ? "1" : "0";
        portablekit::install::write_settings_file(root, entries);
    } catch (const std::exception &error) {
        std::cerr << "[recruitment] cannot save settings: " << error.what() << std::endl;
    }
}

inline void install(const Campaign *edition_campaign = nullptr) {
    campaign = edition_campaign;
    virtual_access_points = campaign_access_points = false;
    next_campaign = 0;
    try {
        const auto entries = portablekit::install::read_settings_file(portablekit::install::user_data_directory());
        if (const auto found = entries.find("game.virtual_access_points"); found != entries.end())
            virtual_access_points = found->second == "1";
        if (campaign) {
            if (const auto found = entries.find(campaign->setting); found != entries.end())
                campaign_access_points = found->second == "1";
        }
    } catch (const std::exception &) {
    }
    portablekit::platform::scan_extras = &extras;
}

inline void reset() {
    virtual_access_points = campaign_access_points = false;
    save();
}

inline void draw() {
#if defined(PORTABLEKIT_HAS_RENDERER)
    using namespace portablekit::ui;
    section("Recruitment");
    if (toggle_row("Virtual access points", virtual_access_points,
                   {campaign_access_points, campaign_access_points ? "Promotion access points are active" : "",
                    "Adds a virtual access point to every scan. Use it to recruit when no nearby Wi-Fi is available."})) {
        virtual_access_points = !virtual_access_points;
        save();
    }
    if (campaign && toggle_row(campaign->label, campaign_access_points,
                   {false, {}, "Cycles through the original promotion's access points, one per scan."})) {
        campaign_access_points = !campaign_access_points;
        save();
    }
#endif
}
} // namespace mgs::recruitment
