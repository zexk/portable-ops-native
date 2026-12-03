#pragma once

#include "voice_banks.hpp"
#include "hle/hle_common.hpp"
#include "install/user_data.hpp"
#include "profile.hpp"
#include "portablekit/hle_extension.hpp"

#if defined(PORTABLEKIT_HAS_RENDERER)
#if defined(PORTABLEKIT_ANDROID_APP)
#include "platform/android_jni.hpp"
#include "install/installer.hpp"
#include <chrono>
#include <future>
#else
#include "ui/file_browser.hpp"
#endif
#include "ui/widgets.hpp"
#endif

#include <algorithm>
#include <array>
#include <cstdio>
#include <exception>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>

namespace mgs::voice_language {

constexpr std::uint32_t kGuestRam = 32u << 20;
// Runtime supports PSP-1000 (32 MiB) and PSP-2000 (64 MiB) memory layouts.
// Keep the extra half out of the game's allocator.
constexpr std::uint32_t kBankRam = 32u << 20;
constexpr std::uint32_t kBankBase = psprecomp::GuestMemory::kPhysicalBase + kGuestRam;
constexpr const char *kDonorPath = "game.voice_disc";
constexpr const char *kUseDonor = "game.use_voice_disc";

inline std::filesystem::path donor;
inline std::filesystem::path active_donor;
inline bool selected = false;
inline bool active = false;
inline std::string status;
inline std::array<std::uint32_t, 512> addresses{};
inline std::unique_ptr<portablekit::IsoImage> movie_disc;

// PO's live comic scenes (flashdemo) play one bank per scene from USRDIR/oss
// (oss_s01_01_02.sep). Its OSS sequence plays dialogue, music and effects
// at the scene's position (exports 0xDEBB2BC3, 0xE7906E3B). Keep the
// voice disc's clips and timing, but address music and effects in the
// active disc's catalogue. Alternate between two slots in reserved RAM.
// Experimental: <PREFIX>_STORY_VOICES=1.
inline std::map<std::uint32_t, std::string> story_banks;  // active bank id -> oss file name
inline std::array<std::uint32_t, 2> story_slots{};
inline unsigned story_next = 0;

inline bool japanese() { return portablekit::game().system_language == 0; }

inline std::array<const char *, 2> other_disc_ids() {
    if (portablekit::game().env_prefix == std::string_view("MGSPOP"))
        return japanese() ? std::array{"ULUS10290", "ULES01003"} : std::array{"ULJM05261", ""};
    return japanese() ? std::array{"ULUS10202", "ULES00645"} : std::array{"ULJM05193", ""};
}

inline void check_disc(portablekit::IsoImage &iso) {
    const auto entry = iso.find("UMD_DATA.BIN");
    std::array<std::uint8_t, 11> header{};
    if (!entry || entry->directory || entry->size < header.size() ||
        iso.read(std::uint64_t(entry->lba) * portablekit::IsoImage::kSectorSize, header) != header.size() ||
        header[4] != '-' || header[10] != '|')
        throw std::runtime_error("Choose an uncompressed PSP disc image");
    std::string id(header.begin(), header.begin() + 10);
    id.erase(4, 1);
    const auto supported = other_disc_ids();
    if (id != supported[0] && id != supported[1])
        throw std::runtime_error(japanese() ? "Choose a US or EU disc of this game" : "Choose the Japanese disc of this game");
}

inline std::filesystem::path installed_donor() {
    namespace install = portablekit::install;
    for (const char *id : other_disc_ids()) {
        if (!*id) continue;
        const auto root = install::default_data_directory(portablekit::game().data_organization, id);
        if (root.empty()) continue;
        const auto found = install::find_installation(root);
        std::error_code error;
        if (found && std::filesystem::is_regular_file(found->disc_image, error)) return found->disc_image;
    }
    return {};
}

inline void save(const std::filesystem::path &image, bool use) {
    namespace install = portablekit::install;
    try {
        const auto root = install::user_data_directory();
        auto settings = install::read_settings_file(root);
        settings[kDonorPath] = install::path_to_utf8(image);
        settings[kUseDonor] = use ? "1" : "0";
        install::write_settings_file(root, settings);
        donor = image;
        selected = use;
        status.clear();
    } catch (const std::exception &error) {
        status = std::string("Cannot save voice preference: ") + error.what();
    }
}

inline void install(psprecomp::Runtime &runtime) {
    // Reserve the extra RAM before the loader allocates its stack. Game
    // allocations still have exactly the original 32 MiB address range.
    const auto block = portablekit::kernel().allocate_block("Regional voice banks", 2, kBankRam, kBankBase);
    if (block < 0) throw std::runtime_error("Could not reserve regional voice memory");
    namespace install = portablekit::install;
    try {
        const auto settings = install::read_settings_file(install::user_data_directory());
        if (const auto found = settings.find(kDonorPath); found != settings.end())
            donor = install::path_from_utf8(found->second);
        if (donor.empty()) donor = installed_donor();
        if (const auto found = settings.find(kUseDonor); found != settings.end()) selected = found->second == "1";
        if (!selected) return;
        auto *original = portablekit::mounted_disc();
        if (!original || donor.empty()) throw std::runtime_error("Voice disc unavailable");
        auto alternate = std::make_unique<portablekit::IsoImage>(donor);
        check_disc(*alternate);
        const auto banks = voice_banks::pair(*original, *alternate);
        if (banks.empty()) throw std::runtime_error("No matching voice banks on the selected disc");
        std::uint32_t at = kBankBase;
        for (const auto &[id, bytes] : banks) {
            if (id >= addresses.size() || bytes.size() > kBankBase + kBankRam - at)
                throw std::runtime_error("Regional voice banks exceed reserved memory");
            runtime.memory().copy_in(at, bytes);
            addresses[id] = at;
            at += (std::uint32_t(bytes.size()) + 15u) & ~15u;
        }
        // Story banks: the active disc's voice banks in USRDIR/oss by id, when
        // the voice disc has one of the same name.
        if (const char *story = portablekit::hle_extension::env("STORY_VOICES"); story && *story == '1') {
            std::uint32_t largest = 0;
            for (const auto &name : original->list("PSP_GAME/USRDIR/oss")) {
                if (name.size() < 7 || !name.starts_with("oss_s") || name[5] < '0' || name[5] > '9' ||
                    !name.ends_with(".sep"))
                    continue;
                const auto own = original->find("PSP_GAME/USRDIR/oss/" + name);
                const auto theirs = alternate->find("PSP_GAME/USRDIR/oss/" + name);
                std::array<std::uint8_t, 4> header{};
                if (!own || !theirs || own->directory || theirs->directory ||
                    original->read(std::uint64_t(own->lba) * portablekit::IsoImage::kSectorSize, header) != 4 ||
                    header[0] != 'S' || header[1] != 'P')
                    continue;
                story_banks[header[2] | header[3] << 8u] = name;
                largest = std::max(largest, theirs->size);
            }
            largest = (largest + 15u) & ~15u;
            if (!story_banks.empty() && 2u * std::uint64_t(largest) <= kBankBase + kBankRam - at) {
                story_slots = {at, at + largest};
                at += 2u * largest;
            } else {
                story_banks.clear();
            }
            std::cout << "[voices] " << story_banks.size() << " story scene banks follow the voice disc\n";
        }
        movie_disc = std::move(alternate);
        active_donor = donor;
        active = true;
        std::cout << "[voices] " << banks.size() << " replacement banks loaded (" << (at - kBankBase) << " bytes)\n";
    } catch (const std::exception &error) {
        status = error.what();
        std::cerr << "[voices] using disc voices: " << status << '\n';
    }
}

inline constexpr std::string_view kMovieDirectory = "/psp_game/usrdir/mpg/";

inline std::string movie_path(std::string_view path) {
    std::string name(path);
    for (auto &letter : name)
        if (letter >= 'A' && letter <= 'Z') letter = char(letter + ('a' - 'A'));
    const auto colon = name.find(':');
    if (colon == std::string::npos || !std::string_view(name).substr(colon + 1).starts_with(kMovieDirectory))
        return {};
    return name.substr(colon + 1);
}

inline std::optional<std::size_t> read_donor_movie(const std::string &name, std::uint64_t offset,
                                                  std::span<std::uint8_t> out) {
    const auto entry = movie_disc->find(name);
    if (!entry || entry->directory) return std::nullopt;
    const auto start = std::uint64_t(entry->lba) * portablekit::IsoImage::kSectorSize;
    if (start + entry->size > movie_disc->size_bytes()) return std::nullopt;
    if (offset >= entry->size) return 0;
    const auto read = movie_disc->read(start + offset, out.first(std::min<std::uint64_t>(out.size(), entry->size - offset)));
    if (offset == 0 && read >= 16) {
        const auto be32 = [&](std::size_t at) {
            return (std::uint32_t(out[at]) << 24) | (std::uint32_t(out[at + 1]) << 16) |
                   (std::uint32_t(out[at + 2]) << 8) | out[at + 3];
        };
        if (std::uint64_t(be32(8)) + be32(12) > entry->size) return std::nullopt;
    }
    return read;
}

inline std::optional<std::size_t> movie(std::string_view path, std::uint64_t offset, std::span<std::uint8_t> out) {
    // These files share their video across US, EU and JP.
    static constexpr std::array<std::string_view, 24> story_movies{
        "s01_01.pmf", "s04_06.pmf", "s05_05.pmf", "s06_02.pmf", "s09_02.pmf", "s09_02b_02.pmf",
        "s10_03a.pmf", "s10_03b.pmf", "s10_03c.pmf", "s12_02_demo1.pmf", "s12_02_demo2.pmf",
        "s14_01_demo1a.pmf", "s14_01_demo1b.pmf", "s14_04.pmf", "s14_05a.pmf", "s14_05b.pmf",
        "s14_05c.pmf", "s15_09.pmf", "s16_03a.pmf", "s16_03b.pmf", "s17_02.pmf", "s17_03.pmf",
        "s18_01.pmf", "s19_01.pmf",
    };
    if (!movie_disc) return std::nullopt;
    const auto name = movie_path(path);
    if (name.empty()) return std::nullopt;
    const auto file = std::string_view(name).substr(kMovieDirectory.size());
    if (std::find(story_movies.begin(), story_movies.end(), file) == story_movies.end()) return std::nullopt;
    return read_donor_movie(name, offset, out);
}

inline constexpr std::string_view kNarration = "/psp_game/usrdir/mpg/mpoplus_op_telop_j.pmf";

// The opening clip uses the guest MPEG player, which opens an ISO extent.
class OpeningMovieFilter final : public portablekit::hle_extension::FileFilter {
public:
    explicit OpeningMovieFilter(std::uint64_t size) : size_(size) {}
    std::uint64_t size() const override { return size_; }
    std::size_t read(std::uint64_t offset, std::uint8_t *destination, std::size_t length) override {
        return movie("disc0:/psp_game/usrdir/mpg/s01_01.pmf", offset,
                     std::span(destination, length)).value_or(0);
    }

private:
    std::uint64_t size_;
};

inline void install_opening_movie_io(portablekit::HleRegistrar &hle) {
    constexpr std::uint32_t kOpen = 0x109F50BCu;
    const std::string library = "IoFileMgrForUser";
    const auto open = hle.bound_function(library, kOpen);
    if (!open) return;
    hle.bind(library, kOpen, [open](portablekit::Runtime &runtime, portablekit::AllegrexContext &ctx) {
        const auto path = movie_disc ? runtime.memory().read_c_string(ctx.gpr[4], 256u) : std::string{};
        open(runtime, ctx);
        const auto fd = ctx.gpr[2];
        const auto *disc = portablekit::mounted_disc();
        if (fd >= 0x80000000u || !disc || !path.starts_with("disc0:/sce_lbn")) return;
        constexpr const char *name = "/psp_game/usrdir/mpg/s01_01.pmf";
        const auto base = disc->find(name);
        if (!base || base->directory) return;
        char raw_path[64];
        std::snprintf(raw_path, sizeof(raw_path), "disc0:/sce_lbn0x%x_size0x%x", base->lba, base->size);
        if (path != raw_path) return;
        const auto donor = movie_disc->find(name);
        std::array<std::uint8_t, 2048> header{};
        if (donor && read_donor_movie(name, 0u, header) == header.size() &&
            portablekit::hle_extension::set_file_filter(fd, std::make_shared<OpeningMovieFilter>(donor->size)))
            std::cout << "[voices] story movie s01_01.pmf from the voice disc" << std::endl;
    });
}

inline bool is_opening_narration(std::string_view name) {
    return name == kNarration ||
           (name.starts_with("/psp_game/usrdir/mpg/naration_") && name.ends_with(".pmf"));
}

inline std::optional<std::size_t> movie_audio(std::string_view path, std::uint64_t offset,
                                              std::span<std::uint8_t> out) {
    if (!movie_disc) return std::nullopt;
    const auto name = movie_path(path);
    if (name == "/psp_game/usrdir/mpg/mpoplus_pv_j.pmf") return read_donor_movie(name, offset, out);
    if (!is_opening_narration(name)) return std::nullopt;
    if (const auto read = read_donor_movie(std::string(kNarration), offset, out)) return read;
    return read_donor_movie("/psp_game/usrdir/mpg/naration_en.pmf", offset, out);
}

inline std::span<const portablekit::MovieAudioSyncPoint> movie_audio_sync(
    std::string_view path, std::uint64_t video_duration, std::uint64_t audio_duration) {
    if (!is_opening_narration(movie_path(path))) return {};
    // The two main cards' fade boundaries in the English and Japanese
    // videos, followed by the respective durations from the PSMF headers.
    static constexpr std::array<portablekit::MovieAudioSyncPoint, 6> english_to_japanese{{
        {0, 0}, {171171, 165165}, {489489, 546546}, {525525, 804804},
        {918918, 1207206}, {936936, 1351350},
    }};
    static constexpr auto japanese_to_english = [] {
        auto points = english_to_japanese;
        for (auto &point : points) std::swap(point.audio_pts, point.video_pts);
        return points;
    }();
    if (audio_duration == 936936 && video_duration == 1351350) return english_to_japanese;
    if (audio_duration == 1351350 && video_duration == 936936) return japanese_to_english;
    return {};
}

inline void bind(psprecomp::Runtime &runtime, psprecomp::AllegrexContext &ctx,
                 std::string_view library, std::uint32_t nid) {
    if (!active || nid != 0xe43865ecu || library != "sound2") return;
    auto &memory = runtime.memory();
    const auto id = ctx.gpr[4];
    const auto original = ctx.gpr[5];
    if (id < addresses.size() && addresses[id] && original && memory.contains(original, 0x10) &&
        memory.load32(original) == (0x5053u | id << 16u) &&
        memory.load32(original + 0xc) == memory.load32(addresses[id] + 0xc)) {
        ctx.set_gpr(5, addresses[id]);
        if (portablekit::env("TRACE_MODULES"))
            std::cout << "[voices] bound replacement bank " << id << '\n';
        return;
    }
    const auto story = story_banks.find(id);
    if (story == story_banks.end() || !original || !memory.contains(original, 0x30) ||
        memory.load32(original) != (0x5053u | id << 16u))
        return;
    const auto entry = movie_disc->find("PSP_GAME/USRDIR/oss/" + story->second);
    if (!entry || entry->size < 0x34u) return;
    std::vector<std::uint8_t> bank(entry->size);
    if (movie_disc->read(std::uint64_t(entry->lba) * portablekit::IsoImage::kSectorSize, bank) != bank.size() ||
        bank[0] != 'S' || bank[1] != 'P')
        return;
    const auto original_size = memory.load32(original + 4);
    if (original_size < 0x30 || original_size > kBankRam || !memory.contains(original, original_size)) return;
    std::vector<std::uint8_t> original_bank(original_size);
    memory.copy_out(original, original_bank);
    if (!voice_banks::remap_story_cues(original_bank, bank)) {
        std::cerr << "[voices] incompatible story cues in " << story->second << '\n';
        return;
    }
    // The active bank's id, at +2 and in the last two bytes.
    bank[2] = bank[bank.size() - 2] = std::uint8_t(id);
    bank[3] = bank[bank.size() - 1] = std::uint8_t(id >> 8u);
    const std::uint32_t slot = story_slots[story_next++ % story_slots.size()];
    memory.copy_in(slot, bank);
    ctx.set_gpr(5, slot);
    std::cout << "[voices] story scene " << story->second << " from the voice disc" << std::endl;
}

#if defined(PORTABLEKIT_ANDROID_APP)
inline std::future<std::filesystem::path> copying;
inline bool replaced_active_disc = false;

inline void choose_android_disc() {
    const auto uri = portablekit::android::pick_document();
    if (!uri) return;
    const auto root = portablekit::install::user_data_directory();
    // Commit the preference only after the new copy passes disc validation.
    const auto folder = root / (donor.parent_path() == root / "voice-a" ? "voice-b" : "voice-a");
    copying = std::async(std::launch::async, [uri = *uri, folder] {
        auto image = portablekit::install::copy_image_document(uri, folder, [](const auto &, auto, auto) {});
        try {
            portablekit::IsoImage iso(image);
            check_disc(iso);
        } catch (...) {
            std::error_code ec;
            std::filesystem::remove(image, ec);
            throw;
        }
        return image;
    });
}
#elif defined(PORTABLEKIT_HAS_RENDERER)
inline std::unique_ptr<portablekit::ui::FileBrowser> browser;
#endif

inline bool screen([[maybe_unused]] bool back) {
#if defined(PORTABLEKIT_HAS_RENDERER) && !defined(PORTABLEKIT_ANDROID_APP)
    using portablekit::ui::FileBrowser;
    if (!browser) return false;
    const auto result = browser->frame(back);
    if (result == FileBrowser::Result::Chosen) {
        try {
            portablekit::IsoImage iso(browser->chosen());
            check_disc(iso);
            save(browser->chosen(), selected);
        } catch (const std::exception &error) {
            status = error.what();
        }
    }
    if (result != FileBrowser::Result::Browsing) browser.reset();
    return true;
#else
    return false;
#endif
}

inline void draw() {
#if defined(PORTABLEKIT_HAS_RENDERER)
    using namespace portablekit::ui;
    const char *disc_voice = japanese() ? "Japanese (disc)" : "English (disc)";
    const char *alternate = japanese() ? "English" : "Japanese";
    bool pending = active != selected || (active && active_donor != donor);
#if defined(PORTABLEKIT_ANDROID_APP)
    if (copying.valid() && copying.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            const auto image = copying.get();
            const auto previous = donor;
            save(image, selected);
            std::error_code ec;
            if (donor == image) {
                if (active && image == active_donor) replaced_active_disc = true;
                const auto root = portablekit::install::user_data_directory();
                if (previous == root / "voice-a" / portablekit::install::kCopiedImageFile ||
                    previous == root / "voice-b" / portablekit::install::kCopiedImageFile)
                    std::filesystem::remove(previous, ec);
            } else {
                std::filesystem::remove(image, ec);
            }
        } catch (const std::exception &error) { status = error.what(); }
    }
    pending = active != selected || (active && (active_donor != donor || replaced_active_disc));
#endif
    if (donor.empty() && !selected)
        info_row("Voices", disc_voice);
    else if (choice_row("Voices", selected ? alternate : disc_voice,
                        {false, pending ? "Applies after restarting" : "",
                         "Changes compatible voices at startup. In-engine story dialogue follows the active disc."}))
        save(donor, !selected);
#if defined(PORTABLEKIT_ANDROID_APP)
    if (button_row("Choose voice disc…", {copying.valid(), copying.valid() ? "Copying disc…" : status,
            "Copy another region's PSP disc of this game into app storage."}))
        choose_android_disc();
#else
    if (button_row("Choose voice disc…", {false, status, "Select another region's PSP disc of this game."}))
        browser = std::make_unique<FileBrowser>(donor.empty() ? FileBrowser::home() : donor.parent_path());
#endif
#endif
}

inline void reset() { if (selected) save(donor, false); }

} // namespace mgs::voice_language
