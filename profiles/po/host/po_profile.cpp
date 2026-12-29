// Everything PortableKit has to be told about Metal Gear Solid: Portable Ops.
// One source for every release; the build picks one with MGS_REGION (US, EU or
// JP), and po_release.hpp has each release's engine addresses. The framework
// reads the rest out of the executable. Values were read off each disc: the id
// and title from PSP_GAME/PARAM.SFO, the hashes from the files, the tag from
// offset 0xD0 of EBOOT.BIN, the image size from the ELF's program headers.

// First: it includes <windows.h> on Windows, before any header that defines
// one-letter macros (stb_vorbis.c defines R, L and C).
#include "discord.hpp"
#include "camera.hpp"
#include "boot_skip.hpp"
#include "crouchwalking.hpp"
#include "detail_distance.hpp"
#include "difficulty.hpp"
#include "fulton.hpp"
#include "fulton_audio_catalog.hpp"
#include "fulton_settings.hpp"
#include "other_saves.hpp"
#include "po_release.hpp"
#include "interpolation.hpp"
#include "presence.hpp"
#include "match_soldiers.hpp"
#include "profile.hpp"
#include "quick_equip.hpp"
#include "recruitment.hpp"
#include "rumble.hpp"
#include "savempo.hpp"
#include "settings_defaults.hpp"
#include "sound_levels.hpp"
#include "voice_language.hpp"
#include "trace_models.hpp"
#include "umd_key_table.hpp"
#include "widescreen.hpp"

#include "psprecomp/elf32.hpp"

namespace portablekit {
namespace {

namespace po = mgs::po;

constexpr InstallEdition kEditions[] = {
    {"ULUS10202", "b64edfa3022f97c184f9d776120a6257bb3041f1f03c00465e1062d41f455957",
     "ca700ea516a98949763410da537a75a08f9723718fab302bcd7ef1e6185cadf8", "po"},
    {"ULES00645", "eda23c8ebab149101f2651ac85fd5db588a48db7bf3c8e97018b231c97bd4c49",
     "3924fb4dbd021f5a15aa8b50af7256c7b6424279db6cec68f82a403b4850b4f4", "po-eu"},
    {"ULJM05193", "15613b39d37ebd082c1c5e6cd31b49ca3d9a77c51c2bffdb9abdcffe18a5dced",
     "195b9cf9fd8b102ca22c2a32b9a5d5462544f1643b5484c9fb1b1f65e9c6a8d2", "po-jp"},
};

struct Release {
    const InstallEdition &edition;
    const char *disc_id_display;
    const char *release_name;
    // The three save slots' SAVEDATA_DIRECTORY: the disc id and the slot.
    const char *save_slots[3];
    std::uint32_t system_language;
    // The title procedure, the global word nonzero on a return to the title,
    // and in title.prx the logo actor's update and its first and last states
    // (boot_skip.hpp; EU from its title scenario, all three by matching
    // title.prx's code).
    std::uint32_t title_procedure, returned;
    std::uint32_t logo_update, logo_first, logo_done;
    std::uint32_t game_sharing, free_vs;
};

#if defined(MGS_REGION_EU)
// Five text languages on the disc, with English as the default.
// The image with BSS ends at 0x301B40.
constexpr Release kRelease{kEditions[1], "ULES-00645", "the European release (version 1.01)",
                           {"ULES00645001", "ULES00645002", "ULES00645003"}, 1u,
                           235u, 0x178u, 0x30618u, 0x30538u, 0x3039Cu, 255u, 253u};
#elif defined(MGS_REGION_JP)
// Japanese console, Japanese. The image with BSS ends at 0x2F7880.
constexpr Release kRelease{kEditions[2], "ULJM-05193", "the Japanese release (version 1.02)",
                           {"ULJM05193001", "ULJM05193002", "ULJM05193003"}, 0u,
                           232u, 0x120u, 0x2F050u, 0x2EF70u, 0x2EDD4u, 250u, 248u};
#else
// North American console, English. The image with BSS ends at 0x2F77C0.
constexpr Release kRelease{kEditions[0], "ULUS-10202", "the North American release (version 1.02)",
                           {"ULUS10202001", "ULUS10202002", "ULUS10202003"}, 1u,
                           232u, 0x120u, 0x2F058u, 0x2EF78u, 0x2EDDCu, 250u, 248u};
#endif

constexpr SaveFolder kSaveFolders[] = {
    {kRelease.save_slots[0], "Save 1", true},
    {kRelease.save_slots[1], "Save 2", true},
    {kRelease.save_slots[2], "Save 3", true},
};

// The player's input step, the actors' action bitsets, the engine's pad state
// and its pointer to the control settings.
constexpr mgs::CameraAddresses kCamera{po::at(0xB12F8u), po::at(0x2F70BCu), po::at(0x2753D8u),
                                       po::at(0x1F11D0u)};

// The camera actor's update, reached through the actor dispatcher.
constexpr std::uint32_t kCameraUpdate = po::at(0x10D304u);
// The orbit's yaw in the camera (s16, 65536 a turn), turned by the orbit
// step 0x10DD08 from its carried turn at +0x32C.
constexpr std::uint32_t kOrbitYaw = 0x328u;

// The view builder and the projection helper it calls (widescreen.hpp).
constexpr mgs::WidescreenAddresses kWidescreen{po::at(0x41124u), po::at(0x55DE0u)};

// The pad update, the item wheel and the calls its commit, drop and send
// modes make (quick_equip.hpp).
constexpr mgs::quick_equip::Addresses kQuickEquip{
    po::at(0x3CE30u), po::at(0x2753DCu), po::at(0x24A87Cu), po::at(0x1F11D0u), po::at(0x2F7060u),
    po::at(0x90C04u), po::at(0x93150u), po::at(0x91768u),  po::at(0x94B7Cu), po::at(0x93970u),
    po::at(0x93D0Cu), po::at(0xCE624u), po::at(0xDC7Cu),   po::kRefusedSound};

// The link bank, its snapshot and the copies between them (difficulty.hpp).
constexpr mgs::difficulty::Addresses kDifficulty{po::at(0x1F11D0u), po::at(0x2228D8u), po::at(0x3E73Cu),
                                                 po::at(0x3F194u), po::at(0x3E8D8u),
                                                 po::kBanksBehindPointers};

// Sounds whose flags do not say what they are (sound_levels.hpp).
//
// A cutscene's streams (the oss_ banks) carry cue categories 0xC8 speech,
// 0xC9 music, 0xCA effects, where everything else has 0; most of their
// music is not flagged as music. A voice with one of those categories
// follows the Cutscenes level alone.
//
// The voice flag covers streamed speech only. Speech and grunts kept as
// ADPCM (type 3) carry no flag: the characters' sets in banks 56-71 and
// 74-82, the lines beside the soldiers' streamed speech in 72-96, and the
// hit grunts in the three-sound banks up to 119. Nor do the headquarters'
// radio calls, streamed from banks 46 and 47. Those count as voices here by
// bank (heard from banks 46, 56, 76, 90, 98 and 99 on 2026-11-12; the rest
// by their matching layout). Banks 53 and 54 look like 46 but are not
// speech: 53 is the truck that brings the squad to a stage.
std::size_t classify_sound(std::size_t flagged, std::uint32_t play, std::uint32_t bank, std::uint32_t category) {
    if (category >= 0xC8u && category <= 0xCAu) return mgs::sound_levels::kCutscenes;
    const std::uint32_t kind = play >> 16 & 0xFu;
    if (kind == 3u && po::voice_bank(bank)) return mgs::sound_levels::kVoice;
    if (kind == 5u && po::radio_bank(bank)) return mgs::sound_levels::kVoice;
    // Fulton's private bank: three foleys, then the soldier's grunt.
    if ((play & 0xFFFFu) == mgs::fulton_audio_catalog::kFirstSound + 3u) return mgs::sound_levels::kVoice;
    return flagged;
}

// sound2's data, US offsets moved to this release (po_release.hpp).
constexpr std::uint32_t kSound2Data = po::kSound2 + po::kSound2Data;
constexpr mgs::sound_levels::Config kSoundLevels{kSound2Data + 0x2D340u, kSound2Data + 0x2D360u, kSound2Data + 0x2D164u,
                                                 kSound2Data + 0x287A0u, po::kSound2 + po::kSound2Mix, &classify_sound,
                                                 true};

void patch_image(psprecomp::Runtime &runtime, const psprecomp::Elf32Image &) {
    // The message appender and the lobby join request's call to it (savempo.hpp),
    // byte for byte the same routine as PO+'s.
    mgs::install_savempo_mark(runtime, {po::at(0x1BF684u), po::at(0x1B86CCu)});
    mgs::match_rules::install_cipher(runtime, po::at(0x1BF684u) + 0x5E4u);
    mgs::install_camera(runtime, kCamera);
    mgs::world_bridge::install(runtime, po::at(0x2F7060u), kQuickEquip.settings);
    mgs::install_camera_follow(runtime, kCameraUpdate, kOrbitYaw, true);
    mgs::install_model_trace(runtime, po::at(0x45EA4u), po::at(0x45954u));
    mgs::install_camera_trace(runtime, kCameraUpdate);
    mgs::install_look(runtime, po::at(0x10A4D8u), po::at(0x1F0FD8u));
    mgs::install_widescreen(runtime, kWidescreen);
    mgs::hud::install(runtime, {po::at(0x4E1D0u), po::at(0x1F1494u), po::at(0x2500D0u)});
    mgs::fulton::install(runtime);
    mgs::crouchwalking::install(runtime);
    mgs::match_rules::install(+[] { return mgs::crouchwalking::enabled; });
    mgs::detail_distance::install(runtime, po::at(0x15324u), po::at(0x20D650u), po::at(0x1EA680u));
    mgs::presence::install(runtime, po::at(0x39A20u));
    mgs::presence::install_gate(runtime, {po::at(0x1B6788u), 0x8110u, 0x30u});
    mgs::discord::install("1572696265886793871", "pon");
    mgs::quick_equip::install(runtime, kQuickEquip);
    // The engine's actor message call, the player's life and the weapon's
    // rounds loaded (rumble.hpp).
    mgs::rumble::install(runtime, {po::at(0x3ADB4u), kQuickEquip.player, 0xBC0u, kQuickEquip.settings, 0x770u});
    mgs::difficulty::install(runtime, kDifficulty);
    mgs::other_saves::install();
    mgs::voice_language::install(runtime);
#if defined(MGS_REGION_JP)
    mgs::recruitment::install(&mgs::recruitment::kRetail);
#else
    mgs::recruitment::install();
#endif
    mgs::cyber_local::install();
    mgs::boot_skip::install(runtime, {po::at(0x3DF48u), po::at(0x220CD8u), po::kBanksBehindPointers,
                                      kRelease.returned, kRelease.title_procedure, kRelease.logo_update,
                                      kRelease.logo_first, kRelease.logo_done,
                                      kRelease.game_sharing, kRelease.free_vs});
}

} // namespace

const GameProfile &game() {
    static const GameProfile profile{
        .app_name = "PortableOpsNative",
        .project_name = "Portable Ops Native",
        .env_prefix = "MGSPO",
        .data_organization = "PortableOpsNative",
        .data_application = kRelease.edition.disc_id,

        .disc_id = kRelease.edition.disc_id,
        .disc_id_display = kRelease.disc_id_display,
        .game_title = "METAL GEAR SOLID PORTABLE OPS",
        .executable_path_on_disc = "PSP_GAME/SYSDIR/EBOOT.BIN",
        .param_sfo_path_on_disc = "PSP_GAME/PARAM.SFO",
        .release_name = kRelease.release_name,
        .encrypted_executable_sha256 = kRelease.edition.encrypted_executable_sha256,
        .executable_sha256 = kRelease.edition.executable_sha256,
#if !defined(PORTABLEKIT_ANDROID_APP) || defined(MGS_ANDROID_MULTI_REGION)
        .install_editions = kEditions,
#endif
        .decryption_tag = mgs::kUmdTag,
        .decryption_key = {},
        .decryption_key_table = mgs::kUmdKeyTable,

        // Relocatable; the image with BSS ends at 0x301B40 at most (EU), well
        // inside the 32 MiB of a PSP-1000 at the usual user base.
        .load_base = psprecomp::kDefaultPspUserLoadBase,
        .guest_ram_bytes = mgs::voice_language::kGuestRam + mgs::voice_language::kBankRam,
        .boot_path = "disc0:/PSP_GAME/SYSDIR/EBOOT.BIN",
        // Stage code arrives as modules (PSP_GAME/USRDIR/stage), not overlay slots.
        .overlay_slots = {},

        .save_game_name = kRelease.edition.disc_id,
        .save_folders = kSaveFolders,
        .save_archive = []() {
            static constexpr SaveArchive reports{101, 100, "Battle report", "Save new report"};
            return &reports;
        }(),

        .adhoc_product_code = kRelease.edition.disc_id,
        .infrastructure_host = &mgs::savempo_host,
        .infrastructure_url = &mgs::savempo_url,
        .default_infrastructure_server = "SaveMPO",
        .settings_defaults = &mgs::settings_defaults,

        .register_extra_hle =
            +[](HleRegistrar &hle) {
                mgs::fulton_assets::install(hle);
                mgs::voice_language::install_opening_movie_io(hle);
                mgs::sound_levels::install(hle, kSoundLevels);
            },
        .patch_loaded_image = &patch_image,
        .module_code_ready =
            +[](psprecomp::Runtime &runtime, std::string_view name, std::uint32_t base,
                std::span<const std::uint8_t> code) {
                mgs::fulton::module_ready(runtime, name, base, code);
                mgs::crouchwalking::module_ready(runtime, name, base);
                mgs::boot_skip::module_ready(runtime, name, base, code);
                mgs::difficulty::module_ready(runtime, name);
                mgs::match_soldiers::module_ready(runtime, name, base, code);
            },
        .before_module_export = &mgs::voice_language::bind,
        .read_movie = &mgs::voice_language::movie,
        .draw_game_settings =
            +[] {
                mgs::boot_skip::draw();
                mgs::analog_stalk::draw();
                mgs::quick_equip::draw();
                mgs::rumble::draw();
                mgs::difficulty::draw();
                mgs::other_saves::draw();
                mgs::recruitment::draw();
                mgs::cyber_local::draw();
                mgs::discord::draw();
                mgs::fulton_settings::draw();
            },
        .reset_game_settings =
            +[] {
                mgs::boot_skip::reset();
                mgs::analog_stalk::reset();
                mgs::quick_equip::reset();
                mgs::rumble::reset();
                mgs::difficulty::reset();
                mgs::other_saves::reset();
                mgs::recruitment::reset();
                mgs::cyber_local::reset();
                mgs::voice_language::reset();
                mgs::discord::reset();
                mgs::fulton_settings::reset();
            },
        .draw_audio_settings = &mgs::sound_levels::draw,
        .reset_audio_settings = &mgs::sound_levels::reset,
        .draw_network_settings = &mgs::match_rules::draw,
        .reset_network_settings = &mgs::match_rules::reset,
        .game_settings_screen = +[](bool back) {
            return mgs::voice_language::screen(back) || mgs::fulton_settings::screen(back);
        },
        .camera = &mgs::kCameraDriver,
        .view_aspect_frame = &mgs::view_aspect_frame,
        .overlay_anchor = &mgs::hud::overlay_anchor,
        .adjustable_fov = true,
        .adjustable_detail_distance = true,
        .interpolation_thresholds = &mgs::kInterpolationThresholds,

        // The game confirms with circle whatever the console says, so report
        // circle and keep the menu, the system dialogs and the default face
        // button in step with it.
        .system_language = kRelease.system_language,
        .confirm_button = 0u,
#if defined(MGS_REGION_EU)
        .selectable_text_language = true,
#endif
        .disc_voice_language = kRelease.system_language == 0u ? "Japanese" : "English",
        .draw_voice_language = &mgs::voice_language::draw,
    };
    return profile;
}

} // namespace portablekit
