#pragma once

// Where each engine address the Portable Ops features use sits in the release
// being built (MGS_REGION: US, EU or JP). The features are written against
// the North American release (ULUS-10202 1.02); at(us) gives the same code or
// data in this one, and fails to compile for an address not in the table.
//
// Found with tools/portable-ops/align.py, which anchors the releases' code on
// instruction shapes found once in each and maps data through the code's
// relocations; every code address here has the same shapes in all three.
// JP (ULJM-05193 1.02) is the US code with small shifts and its data 0xC0
// later. EU (ULES-00645 1.01) moves more, and keeps two banks behind pointers
// where the others have them in place: the global variables (US 0x220CD8)
// and the link bank's snapshot (US 0x2228D8). Their rows hold the pointers'
// addresses; kBanksBehindPointers says so.

#include <cstdint>

namespace mgs::po {

inline constexpr std::uint32_t kEngine = 0x08804000u;

#if defined(MGS_REGION_EU)
inline constexpr bool kBanksBehindPointers = true;
#else
inline constexpr bool kBanksBehindPointers = false;
#endif

struct Moved {
    std::uint32_t us, eu, jp;
};
// US, EU, JP offsets from the engine's base.
inline constexpr Moved kMoved[] = {
    {0xC918u, 0xCC34u, 0xC918u},
    {0xDC7Cu, 0xDF98u, 0xDC7Cu},
    {0xE540u, 0xE85Cu, 0xE540u},
    {0x14A08u, 0x14D78u, 0x14A5Cu},
    {0x14B00u, 0x14E70u, 0x14B54u},
    {0x15324u, 0x156C4u, 0x15378u},
    {0x39A20u, 0x3AD3Cu, 0x399F4u},
    {0x3A478u, 0x3B794u, 0x3A44Cu},
    {0x3ADB4u, 0x3C0D0u, 0x3AD88u},
    {0x3BB18u, 0x3CE44u, 0x3BAECu},
    {0x3BC8Cu, 0x3CFB8u, 0x3BC60u},
    {0x3CE30u, 0x3E130u, 0x3CE04u},
    {0x3DF48u, 0x3F248u, 0x3DF1Cu},
    {0x3E73Cu, 0x3FA3Cu, 0x3E710u},
    {0x3E8D8u, 0x3FBA8u, 0x3E8ACu},
    {0x3F194u, 0x40434u, 0x3F168u},
    {0x41124u, 0x423C4u, 0x410F8u},
    {0x45954u, 0x46BF4u, 0x45928u},
    {0x45EA4u, 0x47144u, 0x45E78u},
    {0x46CF8u, 0x47F98u, 0x46CCCu},
    {0x47378u, 0x48618u, 0x4734Cu},
    {0x47394u, 0x48634u, 0x47368u},
    {0x47418u, 0x486B8u, 0x473ECu},
    {0x4E1D0u, 0x4F838u, 0x4E1A4u},
    {0x55DE0u, 0x577B8u, 0x55DB4u},
    {0x7F264u, 0x80D18u, 0x7F238u},
    {0x7F634u, 0x810E8u, 0x7F608u},
    {0x7F69Cu, 0x81150u, 0x7F670u},
    {0x90C04u, 0x92DC8u, 0x90BD8u},
    {0x91768u, 0x9392Cu, 0x9173Cu},
    {0x93150u, 0x95360u, 0x93124u},
    {0x93970u, 0x95B80u, 0x93944u},
    {0x93D0Cu, 0x95F1Cu, 0x93CE0u},
    {0x94B7Cu, 0x96DA0u, 0x94B50u},
    {0xB12F8u, 0xB3A08u, 0xB12B8u},
    {0xB1E84u, 0xB4594u, 0xB1E44u},
    {0xB2024u, 0xB4734u, 0xB1FE4u},
    {0xC488Cu, 0xC70B4u, 0xC484Cu},
    {0xCE624u, 0xD0FC4u, 0xCE5E4u},
    {0x10174Cu, 0x1044B0u, 0x10170Cu},
    {0x105564u, 0x1082C8u, 0x105524u},
    {0x10A4D8u, 0x10D264u, 0x10A498u},
    {0x10D304u, 0x110090u, 0x10D2C4u},
    {0x1B6788u, 0x1BA640u, 0x1B6738u},
    {0x1B86CCu, 0x1BC584u, 0x1B867Cu},
    {0x1BF684u, 0x1C353Cu, 0x1BF634u},
    {0x1C5AD8u, 0x1C9988u, 0x1C5A88u},
    {0x1C5B20u, 0x1C99D0u, 0x1C5AD0u},
    {0x1C5B68u, 0x1C9A18u, 0x1C5B18u},
    {0x1C5B90u, 0x1C9A40u, 0x1C5B40u},
    {0x1C5BC0u, 0x1C9A70u, 0x1C5B70u},
    {0x1D779Cu, 0x1DB63Cu, 0x1D775Cu},
    {0x1EA680u, 0x1F2660u, 0x1EA730u},
    {0x1F0FD8u, 0x1F9C1Cu, 0x1F1098u},
    {0x1F11D0u, 0x1F9E14u, 0x1F1290u},
    {0x1F1494u, 0x1FA0E4u, 0x1F1554u},
    {0x20D650u, 0x2166E0u, 0x20D710u},
    {0x20F790u, 0x219640u, 0x20F850u},
    {0x220CD8u, 0x1F9E1Cu, 0x220D98u},
    {0x2228D8u, 0x1F9E18u, 0x222998u},
    {0x24A87Cu, 0x23FB80u, 0x24A93Cu},
    {0x2500D0u, 0x244FE0u, 0x250190u},
    {0x258B74u, 0x24DA84u, 0x258C34u},
    {0x258F8Cu, 0x24DE9Cu, 0x25904Cu},
    {0x26E818u, 0x2637A8u, 0x26E8D8u},
    {0x2753D8u, 0x26A688u, 0x275498u},
    {0x2753DCu, 0x26A68Cu, 0x27549Cu},
    {0x2F7060u, 0x301370u, 0x2F7120u},
    {0x2F70BCu, 0x3013CCu, 0x2F717Cu},
};

// Sound effects 0x145 to 0x171 are 3 later in JP (its engine code plays
// them so); the others keep their numbers.
#if defined(MGS_REGION_JP)
inline constexpr std::uint32_t kSoundShift = 3u;
#else
inline constexpr std::uint32_t kSoundShift = 0u;
#endif
inline constexpr std::uint32_t kBannerSound = 0x147u + kSoundShift;   // the capture banner's jingle
inline constexpr std::uint32_t kRefusedSound = 0x153u + kSoundShift;  // the item wheel's refusal

// Where sound2 loads (seen in headless boots, 2026-11-19), how much later
// its data sits than in the US module, and its mixer routine (sound_levels).
// JP's sound2.prx is the US one byte for byte; EU's data is 0x140 later.
#if defined(MGS_REGION_EU)
inline constexpr std::uint32_t kSound2 = 0x08B1A100u, kSound2Data = 0x140u, kSound2Mix = 0x8DF8u;
#else
inline constexpr std::uint32_t kSound2 = 0x08B10100u, kSound2Data = 0u, kSound2Mix = 0x8CA0u;
#endif

// The sound catalogue (SHDS, US 0x1D779C): JP has 3 banks and 18 sounds more
// than US and EU, and numbers its banks otherwise (paired by name with
// tools/portable-ops/regions.py banks; EU numbers them as US). Fulton reuses
// two of the game's banks, segrp_75_furuton and the two-sound bank after it,
// and their sounds, and appends a bank and four sounds of its own.
#if defined(MGS_REGION_JP)
inline constexpr std::uint32_t kCatalogBanks = 286u, kCatalogSounds = 2665u;
inline constexpr std::uint32_t kFultonBank = 0x73u, kFultonSound = 0x60Cu, kLiftBank = 0x74u, kLiftSound = 0x60Du;
#else
inline constexpr std::uint32_t kCatalogBanks = 283u, kCatalogSounds = 2647u;
inline constexpr std::uint32_t kFultonBank = 0x31u, kFultonSound = 0x271u, kLiftBank = 0x32u, kLiftSound = 0x272u;
#endif
// The banks whose unflagged sounds are voices (sound_levels): US and EU
// 56-119 (character sets, soldiers' lines, hit grunts) and the radio calls
// 46-47; JP has them at 42-44, 48-61 and 63-108 (US 73 has no JP partner)
// and 112-113.
constexpr bool voice_bank(std::uint32_t bank) {
#if defined(MGS_REGION_JP)
    return (bank >= 42u && bank <= 44u) || (bank >= 48u && bank <= 61u) || (bank >= 63u && bank <= 108u);
#else
    return bank >= 56u && bank <= 119u;
#endif
}
constexpr bool radio_bank(std::uint32_t bank) {
#if defined(MGS_REGION_JP)
    return bank == 112u || bank == 113u;
#else
    return bank == 46u || bank == 47u;
#endif
}

// The release's offset of the US engine offset `us`.
consteval std::uint32_t offset(std::uint32_t us) {
    for (const Moved &m : kMoved)
        if (m.us == us) {
#if defined(MGS_REGION_EU)
            return m.eu;
#elif defined(MGS_REGION_JP)
            return m.jp;
#else
            return m.us;
#endif
        }
    throw "po_release.hpp: engine address not mapped for the other releases";
}

// The release's address of the US engine offset `us`.
consteval std::uint32_t at(std::uint32_t us) { return kEngine + offset(us); }

} // namespace mgs::po
