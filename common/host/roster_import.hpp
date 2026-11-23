#pragma once

#include "install/user_data.hpp"
#include "save_data/save_transfer.hpp"
#include "soldier_types.h"

#if defined(PORTABLEKIT_HAS_RENDERER)
#include "ui/file_browser.hpp"
#include "ui/widgets.hpp"
#endif

#include <algorithm>
#include <exception>
#include <memory>
#include <span>
#include <stdexcept>

namespace mgs::roster_import {

namespace sd = portablekit::savedata;
namespace install = portablekit::install;
namespace fs = std::filesystem;

// Both games' titles pass this same key to the legacy PO savedata reader.
inline constexpr sd::Block kLegacySaveKey{
    0x0a, 0xff, 0xba, 0x98, 0x13, 0x34, 0xfd, 0xac,
    0x55, 0x26, 0x81, 0xfa, 0xed, 0xde, 0xbc, 0x76};
constexpr auto kFile = "00000000.000";
constexpr auto kSetting = "game.po_donor";
constexpr std::size_t kRoster = 0x77c, kRecord = 0x88, kSlots = 100;
inline std::string target_disc;
inline fs::path selected;
inline std::string status;

constexpr std::size_t size(mpo_release edition) {
    return edition == MPO_PO_EU ? 0xa638u : 0xa610u;
}

inline std::uint32_t word(std::span<const std::uint8_t> data, std::size_t offset) {
    return std::uint32_t(data[offset]) | std::uint32_t(data[offset + 1]) << 8 |
           std::uint32_t(data[offset + 2]) << 16 | std::uint32_t(data[offset + 3]) << 24;
}

// PO+ reads only the clear count and roster in this payload. It requires
// the size of its local PO format and applies its own PO-to-PO+ rules.
inline bool adapt(std::vector<std::uint8_t> &data, mpo_release source, mpo_release target) {
    if (source < MPO_PO_US || source > MPO_PO_EU || target < MPO_PO_US || target > MPO_PO_EU)
        return false;
    const auto length = size(source);
    if (data.size() < length || data.size() - length >= 16 ||
        !std::all_of(data.begin() + length, data.end(), [](std::uint8_t byte) { return byte == 0; }) ||
        word(data, 0) != (source == MPO_PO_EU ? 0x455d45cdu : 0x4531e19cu))
        return false;
    data.resize(length);
    if (source != target) {
        for (std::size_t i = 0; i < kSlots; ++i) {
            const auto record = kRoster + i * kRecord;
            if (word(data, record) == 0 || !(data[record + 0xc] & 1)) continue;
            const std::uint32_t type = word(data, record + 4);
            if (mpo_soldier_type(source, target, type) < 0)
                data[record + 0xc] &= 0xfeu;
        }
    }
    data.resize(size(target));
    return true;
}

inline std::shared_ptr<const sd::ReadOnlySave> read(const fs::path &folder, const std::string &target) {
    std::error_code ec;
    if (fs::file_size(folder / "PARAM.SFO", ec) > 65536 || ec ||
        fs::file_size(folder / kFile, ec) > size(MPO_PO_EU) + 32 || ec)
        throw std::runtime_error("Choose a Portable Ops save folder containing PARAM.SFO and 00000000.000.");
    auto save = sd::load_save_folder(folder, {"", "", kFile, kLegacySaveKey});
    if (save.status != sd::LoadStatus::Ok)
        throw std::runtime_error(save.reason.empty() ? "Could not read the Portable Ops save." : save.reason);
    const std::string disc = save.directory.substr(0, 9);
    if (!adapt(save.contents.data, mpo_release_from_disc(disc.c_str()), mpo_release_from_disc(target.c_str())))
        throw std::runtime_error("This folder does not contain a supported Portable Ops roster.");
    return std::make_shared<sd::ReadOnlySave>(sd::ReadOnlySave{{target, "001", kFile, {}}, std::move(save.contents)});
}

inline void select(const fs::path &folder) {
    try {
        const auto donor = folder.empty() ? nullptr : read(folder, target_disc);
        const auto root = install::user_data_directory();
        auto settings = install::read_settings_file(root);
        if (folder.empty()) settings.erase(kSetting);
        else settings[kSetting] = install::path_to_utf8(folder);
        install::write_settings_file(root, settings);
        sd::set_read_only_save(donor);
        selected = folder;
        status.clear();
    } catch (const std::exception &error) {
        status = error.what();
    }
}

inline void install_donor(const char *legacy_disc) {
    target_disc = legacy_disc;
    try {
        const auto settings = install::read_settings_file(install::user_data_directory());
        if (const auto found = settings.find(kSetting); found != settings.end()) {
            selected = install::path_from_utf8(found->second);
            sd::set_read_only_save(read(selected, target_disc));
        }
    } catch (const std::exception &error) {
        status = error.what();
    }
}

#if defined(PORTABLEKIT_HAS_RENDERER)
inline std::unique_ptr<portablekit::ui::FileBrowser> browser;
#endif

inline bool screen([[maybe_unused]] bool back) {
#if defined(PORTABLEKIT_HAS_RENDERER)
    using portablekit::ui::FileBrowser;
    if (!browser) return false;
    const auto result = browser->frame(back);
    if (result == FileBrowser::Result::Chosen) select(browser->chosen());
    if (result != FileBrowser::Result::Browsing) browser.reset();
    return true;
#else
    return false;
#endif
}

inline void draw() {
#if defined(PORTABLEKIT_HAS_RENDERER)
    using namespace portablekit::ui;
    const std::string detail = status.empty() ? install::path_to_utf8(selected.filename()) : status;
    if (button_row("Choose PO save for import…", {false, detail, "Uses this Portable Ops save when starting a new game."})) {
        FileBrowser::Options options;
        options.extensions.clear();
        options.empty_note = "No folders here.";
        options.choose_folder = "Use this save folder";
        options.choose_on_open = [](const fs::path &folder) {
            std::error_code ec;
            return fs::is_regular_file(folder / kFile, ec) && fs::is_regular_file(folder / "PARAM.SFO", ec);
        };
        browser = std::make_unique<FileBrowser>(selected.empty() ? FileBrowser::home() : selected.parent_path(),
                                                std::move(options));
    }
    if (!selected.empty() && button_row("Clear PO import source")) select({});
#endif
}

} // namespace mgs::roster_import
