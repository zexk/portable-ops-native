#pragma once

// Game > Other games' saves (PO ULUS-10202 1.02): on a PSP, the title gives a
// special unit for each of four saves it finds on the memory stick. The port
// has no such saves, so each one can be simulated
// (portablekit::savedata::set_simulated_saves; a save really on the memory
// stick loads as usual).
//
// At its start the title's script asks its save-data actor for each folder
// (scenario procs 203-211). The actor lists ms0:PSP/SAVEDATA, where a
// simulated folder appears, then AUTOLOADs it, which succeeds with no data;
// the script only looks at whether it succeeded (checked headless). A
// success sets a global variable (all four read 1 live), and when a cleared
// game is loaded the title admits the special unit it names unless the roster
// already has one (docs: gcl.md, progress and
// unlock variables):
//
//   folder         variable  unit
//   ULUS10006      0x17E     11 Teliko
//   ULUS10077      0x17F     12 Venus
//   ULUS10108      0x1AC      5 Zero
//   ULUS10202201   0x1AD     19 Gako
//
// The folders are the US product ids of Metal Gear Ac!d, Ac!d 2 and Metal
// Gear Solid Digital Graphic Novel, and a Portable Ops save named 201 (the
// script calls it "gako"). Checked live 2026-11-18: loading a cleared save
// with all four on admitted all four units. PO+ asks for none of them.
//
// The EU (ULES-00645 1.01) and JP (ULJM-05193 1.02) titles ask the same way
// for their own region's releases: ULES00008, ULES00284, ULES00382 and
// ULES00645201; ULJM05001, ULJM05047, ULJM05150 and ULJM05193201 (read from
// each title's scenario; both asked for and got all four live on 2026-11-30,
// admission untried without a cleared save).

#include "install/user_data.hpp"
#include "save_data/save_transfer.hpp"

#if defined(PORTABLEKIT_HAS_RENDERER)
#include "ui/widgets.hpp"
#endif

#include <array>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

namespace mgs::other_saves {

struct Save {
    const char *label, *key, *folder, *help;
};
#if defined(MGS_REGION_EU)
inline constexpr const char *kFolders[] = {"ULES00008", "ULES00284", "ULES00382", "ULES00645201"};
#elif defined(MGS_REGION_JP)
inline constexpr const char *kFolders[] = {"ULJM05001", "ULJM05047", "ULJM05150", "ULJM05193201"};
#else
inline constexpr const char *kFolders[] = {"ULUS10006", "ULUS10077", "ULUS10108", "ULUS10202201"};
#endif
inline constexpr std::array<Save, 4> kSaves{{
    {"Metal Gear Ac!d", "game.save_acid", kFolders[0], "The title finds a Metal Gear Ac!d save and gives Teliko."},
    {"Metal Gear Ac!d 2", "game.save_acid2", kFolders[1], "The title finds a Metal Gear Ac!d 2 save and gives Venus."},
    {"Digital Graphic Novel", "game.save_dgn", kFolders[2],
     "The title finds a Metal Gear Solid Digital Graphic Novel save and gives Zero."},
    {"Portable Ops save 201", "game.save_po201", kFolders[3],
     "The title finds a Portable Ops save named 201 and gives Gako."},
}};
inline std::array<bool, kSaves.size()> on{};

inline void apply() {
    std::vector<std::string> folders;
    for (std::size_t i = 0; i < kSaves.size(); ++i)
        if (on[i]) folders.emplace_back(kSaves[i].folder);
    portablekit::savedata::set_simulated_saves(std::move(folders));
}

inline void install() {
    try {
        const auto entries = portablekit::install::read_settings_file(portablekit::install::user_data_directory());
        for (std::size_t i = 0; i < kSaves.size(); ++i)
            if (const auto found = entries.find(kSaves[i].key); found != entries.end()) on[i] = found->second == "1";
    } catch (const std::exception &) {
    }
    apply();
}

inline void save() {
    apply();
    try {
        const auto root = portablekit::install::user_data_directory();
        auto entries = portablekit::install::read_settings_file(root);
        for (std::size_t i = 0; i < kSaves.size(); ++i) entries[kSaves[i].key] = on[i] ? "1" : "0";
        portablekit::install::write_settings_file(root, entries);
    } catch (const std::exception &error) {
        std::cerr << "[other-saves] cannot save setting: " << error.what() << std::endl;
    }
}

inline void reset() {
    on.fill(false);
    save();
}

inline void draw() {
#if defined(PORTABLEKIT_HAS_RENDERER)
    using namespace portablekit::ui;
    section("Other games' saves");
    for (std::size_t i = 0; i < kSaves.size(); ++i)
        if (toggle_row(kSaves[i].label, on[i], {false, {}, kSaves[i].help})) {
            on[i] = !on[i];
            save();
        }
#endif
}
} // namespace mgs::other_saves
