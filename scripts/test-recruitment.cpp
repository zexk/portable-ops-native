// c++ -std=c++20 -Iportablekit/host scripts/test-recruitment.cpp -o out/test-recruitment
// out/test-recruitment
#include "../common/host/recruitment.hpp"

#include <cassert>
#include <set>

portablekit::install::SettingsEntries saved;
std::filesystem::path portablekit::install::user_data_directory() { return {}; }
portablekit::install::SettingsEntries portablekit::install::read_settings_file(const std::filesystem::path &) { return saved; }
void portablekit::install::write_settings_file(const std::filesystem::path &, const SettingsEntries &entries) { saved = entries; }

int main() {
    using namespace mgs::recruitment;
    const auto scan = [] {
        return portablekit::platform::scan_extras();
    };

    install();
    assert(scan().empty());

    saved = {{"game.virtual_access_points", "1"}, {kRetail.setting, "1"}, {kArcade.setting, "1"}};
    install(); // US and EU ignore both promotion preferences.
    const auto first = scan();
    const auto second = scan();
    assert(first.size() == 1 && second.size() == 1);
    assert(first[0].signal == 100);
    assert(first[0].ssid.starts_with("PortableKit AP "));
    assert(first[0].bssid != second[0].bssid);

    for (const auto *edition : {&kRetail, &kArcade}) {
        install(edition);
        std::set<std::array<std::uint8_t, 6>> bssids;
        for (const auto ssid : edition->networks) {
            const auto result = scan();
            assert(result.size() == 1 && result[0].ssid == ssid);
            assert(bssids.insert(result[0].bssid).second);
        }
        assert(scan().at(0).ssid == edition->networks.front());
        reset();
        assert(scan().empty());
        assert(saved.at("game.virtual_access_points") == "0" && saved.at(edition->setting) == "0");
    }
}
