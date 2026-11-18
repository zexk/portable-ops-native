// Everything PortableKit has to be told about Metal Gear Solid: Portable Ops
// (USA, ULUS10202, disc version 1.02). The framework reads the rest out of the
// executable. Values were read off the disc: the id and title from
// PSP_GAME/PARAM.SFO, the hashes from the files, the tag from offset 0xD0 of
// EBOOT.BIN, the image size from the ELF's program headers.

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
#include "interpolation.hpp"
#include "presence.hpp"
#include "profile.hpp"
#include "quick_equip.hpp"
#include "savempo.hpp"
#include "settings_defaults.hpp"
#include "sound_levels.hpp"
#include "trace_models.hpp"
#include "umd_key_table.hpp"
#include "widescreen.hpp"

#include "psprecomp/elf32.hpp"

namespace portablekit {
namespace {

// The game's three save slots: SAVEDATA_DIRECTORY is the disc id and the slot.
constexpr SaveFolder kSaveFolders[] = {
    {"ULUS10202001", "Save 1", true},
    {"ULUS10202002", "Save 2", true},
    {"ULUS10202003", "Save 3", true},
};

// The player's input step, the actors' action bitsets, the engine's pad state
// and its pointer to the control settings.
constexpr mgs::CameraAddresses kCamera{0x08804000u + 0xB12F8u, 0x08804000u + 0x2F70BCu, 0x08804000u + 0x2753D8u,
                                       0x08804000u + 0x1F11D0u};

// The camera actor's update, reached through the actor dispatcher.
constexpr std::uint32_t kCameraUpdate = 0x08804000u + 0x10D304u;
// The orbit's yaw in the camera (s16, 65536 a turn), turned by the orbit
// step 0x10DD08 from its carried turn at +0x32C.
constexpr std::uint32_t kOrbitYaw = 0x328u;

// The view builder and the x scale it loads.
constexpr mgs::WidescreenAddresses kWidescreen{0x08804000u + 0x41124u, 0x08804000u + 0x1E5728u};

// The pad update, the item wheel and the calls its commit, drop and send
// modes make (quick_equip.hpp).
constexpr std::uint32_t kEngine = 0x08804000u;
constexpr mgs::quick_equip::Addresses kQuickEquip{
    kEngine + 0x3CE30u, kEngine + 0x2753DCu, kEngine + 0x24A87Cu, kEngine + 0x1F11D0u, kEngine + 0x2F7060u,
    kEngine + 0x90C04u, kEngine + 0x93150u, kEngine + 0x91768u,  kEngine + 0x94B7Cu, kEngine + 0x93970u,
    kEngine + 0x93D0Cu, kEngine + 0xCE624u, kEngine + 0xDC7Cu};

// The link bank, its snapshot and the copies between them (difficulty.hpp).
constexpr mgs::difficulty::Addresses kDifficulty{kEngine + 0x1F11D0u, kEngine + 0x2228D8u, kEngine + 0x3E73Cu,
                                                 kEngine + 0x3F194u, kEngine + 0x3E8D8u};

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
    if (kind == 3u && bank >= 56u && bank <= 119u) return mgs::sound_levels::kVoice;
    if (kind == 5u && (bank == 46u || bank == 47u)) return mgs::sound_levels::kVoice;
    // Fulton's private bank: three foleys, then the soldier's grunt.
    if ((play & 0xFFFFu) == mgs::fulton_audio_catalog::kFirstSound + 3u) return mgs::sound_levels::kVoice;
    return flagged;
}

// sound2 is loaded at 0x08B10100 in this build.
constexpr std::uint32_t kSound2 = 0x08B10100u;
constexpr mgs::sound_levels::Config kSoundLevels{kSound2 + 0x2D340u, kSound2 + 0x2D360u, kSound2 + 0x2D164u,
                                                 kSound2 + 0x287A0u, kSound2 + 0x8CA0u, &classify_sound, true};

void patch_image(psprecomp::Runtime &runtime, const psprecomp::Elf32Image &) {
    // The message appender and the lobby join request's call to it (savempo.hpp),
    // byte for byte the same routine as PO+'s.
    mgs::install_savempo_mark(runtime, {0x08804000u + 0x1BF684u, 0x08804000u + 0x1B86CCu});
    mgs::install_camera(runtime, kCamera);
    mgs::install_camera_follow(runtime, kCameraUpdate, kOrbitYaw);
    mgs::install_model_trace(runtime, 0x08804000u + 0x45EA4u, 0x08804000u + 0x45954u);
    mgs::install_camera_trace(runtime, kCameraUpdate);
    mgs::install_look(runtime, 0x08804000u + 0x10A4D8u, 0x08804000u + 0x1F0FD8u);
    mgs::install_widescreen(runtime, kWidescreen);
    mgs::fulton::install(runtime);
    mgs::crouchwalking::install(runtime);
    mgs::detail_distance::install(runtime, 0x08804000u + 0x15324u, 0x08804000u + 0x20D650u, 0x08804000u + 0x1EA680u);
    mgs::presence::install(runtime, 0x08804000u + 0x39A20u);
    mgs::discord::install("1572696265886793871");
    mgs::quick_equip::install(runtime, kQuickEquip);
    mgs::difficulty::install(runtime, kDifficulty);
    mgs::other_saves::install();
    mgs::boot_skip::install(runtime, {0x08804000u + 0x3DF48u, 0x08804000u + 0x220CD8u, false, 0x120u, 232u,
                                      0x2F058u, 0x2EF78u, 0x2EDDCu});
}

} // namespace

const GameProfile &game() {
    static const GameProfile profile{
        .app_name = "PortableOpsNative",
        .project_name = "Portable Ops Native",
        .env_prefix = "MGSPO",
        .data_organization = "PortableOpsNative",
        .data_application = "ULUS10202",

        .disc_id = "ULUS10202",
        .disc_id_display = "ULUS-10202",
        .game_title = "METAL GEAR SOLID PORTABLE OPS",
        .executable_path_on_disc = "PSP_GAME/SYSDIR/EBOOT.BIN",
        .param_sfo_path_on_disc = "PSP_GAME/PARAM.SFO",
        .release_name = "the North American release (version 1.02)",
        // EBOOT.BIN, and what it decrypts to (identical to BOOT.BIN on the disc).
        .encrypted_executable_sha256 = "b64edfa3022f97c184f9d776120a6257bb3041f1f03c00465e1062d41f455957",
        .executable_sha256 = "ca700ea516a98949763410da537a75a08f9723718fab302bcd7ef1e6185cadf8",
        .decryption_tag = mgs::kUmdTag,
        .decryption_key = {},
        .decryption_key_table = mgs::kUmdKeyTable,

        // Relocatable; the image with BSS ends at 0x2F77C0, well inside the
        // 32 MiB of a PSP-1000 at the usual user base.
        .load_base = psprecomp::kDefaultPspUserLoadBase,
        .guest_ram_bytes = 32u * 1024u * 1024u,
        .boot_path = "disc0:/PSP_GAME/SYSDIR/EBOOT.BIN",
        // Stage code arrives as modules (PSP_GAME/USRDIR/stage), not overlay slots.
        .overlay_slots = {},

        .save_game_name = "ULUS10202",
        .save_folders = kSaveFolders,

        .adhoc_product_code = "ULUS10202",
        .infrastructure_host = &mgs::savempo_host,
        .infrastructure_url = &mgs::savempo_url,
        .settings_defaults = &mgs::settings_defaults,

        .register_extra_hle =
            +[](HleRegistrar &hle) {
                mgs::fulton_assets::install(hle);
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
            },
        .draw_game_settings =
            +[] {
                mgs::boot_skip::draw();
                mgs::analog_stalk::draw();
                mgs::quick_equip::draw();
                mgs::difficulty::draw();
                mgs::other_saves::draw();
                mgs::discord::draw();
                mgs::fulton_settings::draw();
            },
        .reset_game_settings =
            +[] {
                mgs::boot_skip::reset();
                mgs::analog_stalk::reset();
                mgs::quick_equip::reset();
                mgs::difficulty::reset();
                mgs::other_saves::reset();
                mgs::discord::reset();
                mgs::fulton_settings::reset();
            },
        .draw_audio_settings = &mgs::sound_levels::draw,
        .reset_audio_settings = &mgs::sound_levels::reset,
        .game_settings_screen = &mgs::fulton_settings::screen,
        .camera = &mgs::kCameraDriver,
        .view_aspect_frame = &mgs::view_aspect_frame,
        .adjustable_fov = true,
        .adjustable_detail_distance = true,
        .interpolation_thresholds = &mgs::kInterpolationThresholds,

        // North American console, English. The game confirms with circle
        // whatever the console says, so report circle and keep the menu,
        // the system dialogs and the default face button in step with it.
        .system_language = 1u,
        .confirm_button = 0u,
    };
    return profile;
}

} // namespace portablekit
