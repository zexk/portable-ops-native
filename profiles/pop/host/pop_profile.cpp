// Everything PortableKit has to be told about Metal Gear Solid: Portable Ops+.
// One source for every release; the build picks one with MGS_REGION (US, EU or
// JP). The framework reads the rest out of the executable. Values were read
// off each disc: the id and title from PSP_GAME/PARAM.SFO, the hashes from the
// files, the tag from offset 0xD0 of EBOOT.BIN, the image size from the ELF's
// program headers. The engine addresses of the other releases were found by
// matching the US code they come from, and for the data the engine shares
// with stages, by linking the same stage for each release (stage-images.py).

// First: it includes <windows.h> on Windows, before any header that defines
// one-letter macros (stb_vorbis.c defines R, L and C).
#include "discord.hpp"
#include "boot_skip.hpp"
#include "camera.hpp"
#include "detail_distance.hpp"
#include "difficulty.hpp"
#include "interpolation.hpp"
#include "match_soldiers.hpp"
#include "presence.hpp"
#include "quick_equip.hpp"
#include "recruitment.hpp"
#include "roster_import.hpp"
#include "rumble.hpp"
#include "profile.hpp"
#include "savempo.hpp"
#include "settings_defaults.hpp"
#include "sound_levels.hpp"
#include "voice_language.hpp"
#include "umd_key_table.hpp"
#include "widescreen.hpp"

#include "psprecomp/elf32.hpp"

namespace portablekit {
namespace {

constexpr std::uint32_t kBase = 0x08804000u;

constexpr InstallEdition kEditions[] = {
    {"ULUS10290", "b939e63771a74ff47465751cfef8ed4f57c35ddd3009cc99d6607064e789ed91",
     "61eaaaa771e5dabcca07b6df62137e39709caa62030f5cc8ddc809e333a6943b", "pop"},
    {"ULES01003", "c4790bf9e3420eb885a64fcedf2ef682b891d70c434092ecb5f1c62a4c86c61b",
     "8291454649b98b5b51fcd28352dbba42b9ce8722d21a01e84e9a2464cce7ecd3", "pop-eu"},
    {"ULJM05261", "daa34f17a345329d4a14602d58c72c9a70108c2b9ce335451dd2e97260d91bfb",
     "1f8f93490d7f5cc57f2e8eec6e70c1f5b6474dd367ddbfd31ce87ef78228a2dc", "pop-jp"},
};

struct Release {
    const InstallEdition &edition;
    const char *disc_id_display;
    const char *release_name;
    // The engine's routine appending a 32-bit value to a network message, and
    // the return address of the lobby join request's call to it (savempo.hpp).
    std::uint32_t append_u32;
    std::uint32_t join_return;
    // The actors' action bitsets, the engine's pad state and its globals.
    std::uint32_t action_flags;
    std::uint32_t set_action;  // the action flag setter (camera.hpp)
    std::uint32_t pad;
    std::uint32_t globals;
    // The view builder and the projection helper it calls (widescreen.hpp).
    std::uint32_t build_view;
    std::uint32_t projection;
    std::uint32_t dispatch_return, handlers, gu;  // 2D layers (hud.hpp)
    std::uint32_t stage_request;  // presence.hpp
    std::uint32_t system_language;
    // The three save slots' SAVEDATA_DIRECTORY: the disc id and the slot.
    const char *save_slots[3];
    // The LOD command's handler and its record table (detail_distance.hpp).
    std::uint32_t register_lod;
    std::uint32_t lod_table;
    // The procedure call, the title procedure's number, and in title.prx the
    // logo actor's update and its first and last states (boot_skip.hpp).
    std::uint32_t call_procedure;
    std::uint32_t title_procedure;
    std::uint32_t logo_update, logo_first, logo_done;
};

#if defined(MGS_REGION_EU)
// Five text languages on the disc, with English as the default.
constexpr Release kRelease{kEditions[1], "ULES-01003", "the European release (version 1.00)",
                           0x1446B0u, 0x13966Cu, 0x299A2Cu, 0xB9B84u, 0x1E6930u, 0x17A6D0u, 0x49968u, 0x5EE74u,
                           0x56E58u, 0x17A9A4u, 0x1D3754u, 0x41FDCu, 1u,
                           {"ULES01003001", "ULES01003002", "ULES01003003"},
                           0x15A68u, 0x19E318u, 0x46738u, 104u, 0x33190u, 0x330B0u, 0x32F14u};
constexpr std::uint32_t kSound2 = 0x08AB3100u, kSound2Data = 0x2C3A4u;
#elif defined(MGS_REGION_JP)
// Japanese console, Japanese.
constexpr Release kRelease{kEditions[2], "ULJM-05261", "the Japanese release (version 1.03)",
                           0x1424DCu, 0x137498u, 0x295E0Cu, 0xB8544u, 0x1E2D10u, 0x1732B0u, 0x48DB4u, 0x5E214u,
                           0x561F8u, 0x173584u, 0x1CD394u, 0x41430u, 0u,
                           {"ULJM05261001", "ULJM05261002", "ULJM05261003"},
                           0x157C0u, 0x196D18u, 0x45B84u, 103u, 0x33048u, 0x32F68u, 0x32DCCu};
constexpr std::uint32_t kSound2 = 0x08AAF100u, kSound2Data = 0x2C924u;
#else
// North American console, English.
constexpr Release kRelease{kEditions[0], "ULUS-10290", "the North American release (version 1.01)",
                           0x142598u, 0x137554u, 0x294D5Cu, 0xB8644u, 0x1E1C60u, 0x1731F0u, 0x48E1Cu, 0x5E27Cu,
                           0x56260u, 0x1734C4u, 0x1CCCD4u, 0x41498u, 1u,
                           {"ULUS10290001", "ULUS10290002", "ULUS10290003"},
                           0x157C0u, 0x196C18u, 0x45BECu, 103u, 0x330A0u, 0x32FC0u, 0x32E24u};
constexpr std::uint32_t kSound2 = 0x08AAE100u, kSound2Data = 0x2C924u;
#endif

constexpr SaveFolder kSaveFolders[] = {
    {kRelease.save_slots[0], "Save 1", true},
    {kRelease.save_slots[1], "Save 2", true},
    {kRelease.save_slots[2], "Save 3", true},
};

// A new game offers to import units from Portable Ops' save on the same memory
// stick (file 00000000.000 of the same region's release: ULUS10202, ULES00645
// or ULJM05193, from each title's scenario); Portable Ops Native keeps it in
// its own data folder for that release.
#if defined(MGS_REGION_EU)
constexpr OtherGameSaves kPortableOpsSaveFolders[] = {{"ULES00645", "PortableOpsNative", "ULES00645"}};
#elif defined(MGS_REGION_JP)
constexpr OtherGameSaves kPortableOpsSaveFolders[] = {{"ULJM05193", "PortableOpsNative", "ULJM05193"}};
#else
constexpr OtherGameSaves kPortableOpsSaveFolders[] = {{"ULUS10202", "PortableOpsNative", "ULUS10202"}};
#endif
constexpr std::span<const OtherGameSaves> kPortableOpsSaves{kPortableOpsSaveFolders};

// The item wheel and the pad (quick_equip.hpp), US 1.01: PO's engine
// functions matched by instruction shape, the data through the code that
// reads it; the buttons sit 8 bytes further into the control settings and
// the refusal sound is 0x17A (JP 0x17D). EU and JP mapped from US with
// tools/portable-ops/align.py; their pad, globals and action flags agree
// with the release table above.
#if defined(MGS_REGION_EU)
constexpr mgs::quick_equip::Addresses kQuickEquip{
    kBase + 0x44B84u, kBase + 0x1E6934u, kBase + 0x1CCB30u, kBase + 0x17A6D0u, kBase + 0x2999D0u,
    kBase + 0x9D378u, kBase + 0x9FB14u, kBase + 0x9E100u,  kBase + 0xA1934u,  kBase + 0xA051Cu,
    kBase + 0xA09FCu, kBase + 0xB8BE4u, kBase + 0xF7E4u,   0x17Au,            8u};
#elif defined(MGS_REGION_JP)
constexpr mgs::quick_equip::Addresses kQuickEquip{
    kBase + 0x43FD0u, kBase + 0x1E2D14u, kBase + 0x1C696Cu, kBase + 0x1732B0u, kBase + 0x295DB0u,
    kBase + 0x9C08Cu, kBase + 0x9E818u, kBase + 0x9CE14u,  kBase + 0xA0540u,  kBase + 0x9F220u,
    kBase + 0x9F68Cu, kBase + 0xB75A4u, kBase + 0xF53Cu,   0x17Du,            8u};
#else
constexpr mgs::quick_equip::Addresses kQuickEquip{
    kBase + 0x44038u, kBase + 0x1E1C64u, kBase + 0x1C62ACu, kBase + 0x1731F0u, kBase + 0x294D00u,
    kBase + 0x9C14Cu, kBase + 0x9E8D8u, kBase + 0x9CED4u,  kBase + 0xA0600u,  kBase + 0x9F2E0u,
    kBase + 0x9F74Cu, kBase + 0xB76A4u, kBase + 0xF53Cu,   0x17Au,            8u};
#endif

// The gate's server list reader (2803) and the connection's list pointer
// (presence.hpp); EU and JP found by the reader's instruction shape.
#if defined(MGS_REGION_EU)
constexpr mgs::presence::Gate kGate{kBase + 0x137228u, 0x9644u, 0x34u};
#elif defined(MGS_REGION_JP)
constexpr mgs::presence::Gate kGate{kBase + 0x135054u, 0x962Cu, 0x34u};
#else
constexpr mgs::presence::Gate kGate{kBase + 0x135110u, 0x962Cu, 0x34u};
#endif

// The engine's actor message call (rumble.hpp), US 0x428E8; EU and JP found
// by its instruction shape, beside each release's actor code.
#if defined(MGS_REGION_EU)
constexpr std::uint32_t kRumbleMessage = kBase + 0x43430u;
#elif defined(MGS_REGION_JP)
constexpr std::uint32_t kRumbleMessage = kBase + 0x42880u;
#else
constexpr std::uint32_t kRumbleMessage = kBase + 0x428E8u;
#endif

constexpr mgs::SaveMpoMark kSaveMpoMark{kBase + kRelease.append_u32, kBase + kRelease.join_return};

// Live and snapshot link-bank pointers are the first two engine globals.
// All/one/restore targets come from the stage-change and snapshot commands.
#if defined(MGS_REGION_EU)
constexpr mgs::difficulty::Addresses kDifficulty{kBase + kRelease.globals, kBase + kRelease.globals + 4u,
    kBase + 0x46F34u, kBase + 0x47934u, kBase + 0x470A4u, true, true};
#elif defined(MGS_REGION_JP)
constexpr mgs::difficulty::Addresses kDifficulty{kBase + kRelease.globals, kBase + kRelease.globals + 4u,
    kBase + 0x46380u, kBase + 0x46D80u, kBase + 0x464F0u, true, true};
#else
constexpr mgs::difficulty::Addresses kDifficulty{kBase + kRelease.globals, kBase + kRelease.globals + 4u,
    kBase + 0x463E8u, kBase + 0x46DE8u, kBase + 0x46558u, true, true};
#endif

// Where sound2 loads in each release, and its three master levels
// (sound_levels.hpp). The voices, the catalogue pointer and the bank count
// sit at the same distances from the masters in all three; the code is at
// the same offsets. Found by matching PO's routines in each release's
// sound2.
//
// Speech and grunts the game does not flag as voices, by bank, as in PO.
// This catalogue (ULUS-10290 1.01, read from the running game) keeps PO's
// banks in order under other ids: PO's 41-54 are 53-66 here and PO's 55-119
// are 94-158, with banks 67-93 and 159 new. So PO's ADPCM voice banks 56-119
// are 95-158 and its radio calls 46 and 47 are 58 and 59. Of the new ones,
// 67-70 and 83-86 have a character set's layout, 75-78 and 87-89 a grunt
// bank's, and 71-74, 79-82 and 90-93 hold unflagged streams beside them (15,
// 7 and 2 a bank), taken for more speech. A soldier's grunt from bank 115
// was heard as an effect before this, on 2026-11-12; the rest is by layout.
// The other releases' bank ids were not read.
std::size_t classify_sound(std::size_t flagged, std::uint32_t play, std::uint32_t bank, std::uint32_t) {
    const std::uint32_t kind = play >> 16 & 0xFu;
    if (kind == 3u && bank >= 67u && bank <= 159u && bank != 94u) return mgs::sound_levels::kVoice;
    if (kind == 5u && (bank == 58u || bank == 59u || (bank >= 71u && bank <= 74u) || (bank >= 79u && bank <= 82u) ||
                       (bank >= 90u && bank <= 93u)))
        return mgs::sound_levels::kVoice;
    return flagged;
}
constexpr mgs::sound_levels::Config kSoundLevels{kSound2 + kSound2Data + 0x1DCu, kSound2 + kSound2Data + 0x1FCu,
                                                 kSound2 + kSound2Data, kSound2 + kSound2Data - 0x49C4u,
                                                 kSound2 + 0x8A1Cu, &classify_sound};

void module_code_ready(psprecomp::Runtime &runtime, std::string_view name, std::uint32_t base,
                       std::span<const std::uint8_t> code) {
    if (name != "mgp_stage") return;
    mgs::match_soldiers::module_ready(runtime, name, base, code);
#if !defined(MGS_REGION_EU) && !defined(MGS_REGION_JP)
    mgs::detail_distance::shadow_in_module(runtime, code);
#endif
    mgs::boot_skip::module_ready(runtime, name, base, code);
    mgs::difficulty::module_ready(runtime, name);
    mgs::install_camera_in_module(runtime, base, code, mgs::kPopPlayerInputShape, kBase + kRelease.action_flags,
                                  kBase + kRelease.pad, kBase + kRelease.globals,
                                  kBase + kRelease.set_action);
    mgs::install_camera_follow_in_module(runtime, base, code);
    // The frame step sits 0x1FC before the globals in every release.
    mgs::install_look_in_module(runtime, base, code, kBase + kRelease.globals - 0x1FCu);
}

void patch_image(psprecomp::Runtime &runtime, const psprecomp::Elf32Image &) {
    mgs::install_savempo_mark(runtime, kSaveMpoMark);
    mgs::match_rules::install_cipher(runtime, kBase + kRelease.append_u32 + 0x5E4u);
    mgs::install_widescreen(runtime, {kBase + kRelease.build_view, kBase + kRelease.projection});
    mgs::hud::install(runtime, {kBase + kRelease.dispatch_return, kBase + kRelease.handlers, kBase + kRelease.gu});
    mgs::presence::install(runtime, kBase + kRelease.stage_request);
    mgs::presence::install_gate(runtime, kGate);
    mgs::difficulty::install(runtime, kDifficulty);
    mgs::discord::install("1572696625606823976", "popn");
    mgs::quick_equip::install(runtime, kQuickEquip);
    mgs::rumble::install(runtime, {kRumbleMessage, kQuickEquip.player, 0xBECu, kQuickEquip.settings, 0x7DCu});
    mgs::world_bridge::install(runtime, kQuickEquip.player, kQuickEquip.settings);
    mgs::voice_language::install(runtime);
    mgs::roster_import::install_donor(kPortableOpsSaveFolders[0].game_name);
#if defined(MGS_REGION_JP)
    mgs::recruitment::install(&mgs::recruitment::kArcade);
#else
    mgs::recruitment::install();
#endif
    mgs::cyber_local::install();
    mgs::match_rules::install();
    // Shadow constants are discovered separately in each US stage module.
    mgs::detail_distance::install(runtime, kBase + kRelease.register_lod, kBase + kRelease.lod_table, 0u);
    // The bank pointer is the word after the globals' two; the return word is var 0x3E4.
    mgs::boot_skip::install(runtime, {kBase + kRelease.call_procedure, kBase + kRelease.globals + 8u, true, 0x3E4u,
                                      kRelease.title_procedure, kRelease.logo_update, kRelease.logo_first,
                                      kRelease.logo_done});
}

} // namespace

const GameProfile &game() {
    static const GameProfile profile{
        .app_name = "PortableOpsPlusNative",
        .project_name = "Portable Ops+ Native",
        .env_prefix = "MGSPOP",
        .data_organization = "PortableOpsPlusNative",
        .data_application = kRelease.edition.disc_id,

        .disc_id = kRelease.edition.disc_id,
        .disc_id_display = kRelease.disc_id_display,
        .game_title = "METAL GEAR SOLID PORTABLE OPS +",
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

        // Relocatable; the image with BSS ends at 0x29A180 at most (EU), well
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
        .other_game_saves = kPortableOpsSaves,

        .adhoc_product_code = kRelease.edition.disc_id,
        .infrastructure_host = &mgs::savempo_host,
        .infrastructure_url = &mgs::savempo_url,
        .default_infrastructure_server = "SaveMPO",
        .settings_defaults = &mgs::settings_defaults,

        .register_extra_hle = +[](HleRegistrar &hle) { mgs::sound_levels::install(hle, kSoundLevels); },
        .patch_loaded_image = &patch_image,
        .module_code_ready = &module_code_ready,
        .before_module_export = &mgs::voice_language::bind,
        .read_movie_audio = &mgs::voice_language::movie_audio,
        .movie_audio_sync = &mgs::voice_language::movie_audio_sync,
        .draw_game_settings =
            +[] {
                mgs::boot_skip::draw();
                mgs::analog_stalk::draw();
                mgs::quick_equip::draw();
                mgs::rumble::draw();
                mgs::difficulty::draw();
                mgs::discord::draw();
                mgs::recruitment::draw();
                mgs::cyber_local::draw();
                mgs::roster_import::draw();
            },
        .reset_game_settings =
            +[] {
                mgs::boot_skip::reset();
                mgs::analog_stalk::reset();
                mgs::quick_equip::reset();
                mgs::rumble::reset();
                mgs::difficulty::reset();
                mgs::discord::reset();
                mgs::recruitment::reset();
                mgs::cyber_local::reset();
                mgs::voice_language::reset();
                if (!mgs::roster_import::selected.empty()) mgs::roster_import::select({});
            },
        .draw_audio_settings = &mgs::sound_levels::draw,
        .reset_audio_settings = &mgs::sound_levels::reset,
        .draw_network_settings = &mgs::match_rules::draw,
        .reset_network_settings = &mgs::match_rules::reset,
        .game_settings_screen = +[](bool back) {
            return mgs::roster_import::screen(back) || mgs::voice_language::screen(back);
        },
        .camera = &mgs::kCameraDriver,
        .view_aspect_frame = &mgs::view_aspect_frame,
        .overlay_anchor = &mgs::hud::overlay_anchor,
        .adjustable_fov = true,
        .adjustable_detail_distance = true,
        .interpolation_thresholds = &mgs::kInterpolationThresholds,

        .system_language = kRelease.system_language,
        // Every release confirms with circle whatever the console says, so
        // report circle and keep the menu, the system dialogs and the default
        // face button in step with it.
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
