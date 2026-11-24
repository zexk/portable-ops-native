// c++ -std=c++20 -O2 -Iportablekit/include -Iportablekit/host scripts/test-match-soldiers.cpp \
//     out/pop/portablekit/CMakeFiles/psprecomp_core.dir/src/*.o -ldl -o out/test-match-soldiers
// out/test-match-soldiers [EDITION-n01.bin ...] (linked stage images)
#include "../common/host/match_soldiers.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace {
using namespace mgs::match_soldiers;

void unused_original(psprecomp::CorpusRuntime &, psprecomp::AllegrexContext &) {}

void check_wire() {
    psprecomp::Runtime runtime;
    auto &memory = runtime.memory();
    psprecomp::AllegrexContext ctx{};
    constexpr std::uint32_t record = 0x08801000, stack = 0x08802000, received = 0x08803000;
    scratch = 0x08804000;
    sites = {.compress_return = 1, .publish_return = 2, .apply_return = 3, .local_publish_return = 4,
             .publish_saved_ra = 0x1c, .apply_record_register = 17};
    original_compress = original_publish = original_lookup = &unused_original;

    std::array<std::uint8_t, 0xe8> california{};
    california.fill(0x32);  // unrelated soldier fields must survive the exchange
    california[kTag] = california[kTag + 1] = 0;
    california[kType] = 76;
    california[kType + 1] = california[kType + 2] = california[kType + 3] = 0;
    memory.copy_in(record, california);
    edition = MPO_POP_US;

    ctx.set_gpr(4, record);
    ctx.set_gpr(5, california.size());
    ctx.set_gpr(31, sites.compress_return);
    compress(runtime, ctx);
    assert(ctx.gpr[4] == scratch && memory.load8(scratch + kTag) == kMagic);
    assert(memory.load8(scratch + kTag + 1) == MPO_POP_US);
    std::array<std::uint8_t, 0xe8> outgoing{}, unchanged{};
    memory.copy_out(scratch, outgoing);
    memory.copy_out(record, unchanged);
    assert(unchanged == california);
    assert(outgoing[kTag + 2] == california[kTag + 2]);

    // Local host marks only the outgoing player-table field.
    ctx.set_gpr(31, sites.publish_return);
    ctx.set_gpr(29, stack);
    ctx.set_gpr(5, 0x111);
    ctx.set_gpr(6, 3);
    ctx.set_gpr(7, record + kTag);
    memory.store32(stack + sites.publish_saved_ra, sites.local_publish_return);
    publish(runtime, ctx);
    assert(ctx.gpr[7] != record + kTag);
    assert(memory.load8(ctx.gpr[7]) == kHostMagic && memory.load8(record + kTag) == 0);
    ctx.set_gpr(7, received + kTag);
    memory.store32(stack + sites.publish_saved_ra, 5);
    memory.copy_in(received, outgoing);
    publish(runtime, ctx);
    assert(ctx.gpr[7] == received + kTag);  // host relays the remote edition

    // Receiving a different region changes only type after the stock record checks.
    ctx.set_gpr(31, sites.apply_return);
    ctx.set_gpr(17, received);
    edition = MPO_POP_JP;
    apply(runtime, ctx);
    auto generic = california;
    generic[kType] = kGeneric;
    std::array<std::uint8_t, 0xe8> applied{};
    memory.copy_out(received, applied);
    assert(applied == generic);

    edition = MPO_POP_US;
    memory.copy_in(received, outgoing);
    apply(runtime, ctx);
    memory.copy_out(received, applied);
    assert(applied == california);

    memory.copy_in(received, california);
    edition = MPO_POP_JP;
    apply(runtime, ctx);
    memory.copy_out(received, applied);
    assert(applied == california);  // stock peer without edition metadata

    auto common = outgoing;
    common[kType] = 24;
    assert(translate(common, MPO_POP_EU) && common[kType] == 26);
    auto italy = california;
    italy[kType] = 50;
    assert(stamp(std::span(italy).subspan(kTag), MPO_POP_EU));
    assert(translate(italy, MPO_POP_US) && italy[kType] == kGeneric);
    auto original = california;
    original[kType] = 18;
    assert(stamp(std::span(original).subspan(kTag), MPO_PO_US));
    assert(translate(original, MPO_POP_US) && original[kType] == kGeneric);
    auto occupied_tag = california;
    occupied_tag[kTag + 1] = 7;
    assert(!stamp(std::span(occupied_tag).subspan(kTag), MPO_POP_US));
    assert(!translate(occupied_tag, MPO_POP_JP) && occupied_tag[kType] == 76);
}

// Extras and the host's stock rules ride above the edition.
void check_rules() {
    namespace rules = mgs::match_rules;
    rules::stage(false);
    rules::stock_setting = false;
    rules::extras = +[]() -> std::uint8_t { return rules::kWideView | rules::kCrouchwalk; };

    // Outside a match nothing is stock; in one, stock until the host speaks.
    assert(!rules::stock());
    rules::stage(true);
    assert(rules::stock());

    // A client sends its extras; a receiver in another region still translates.
    std::array<std::uint8_t, 0xe8> record{};
    record[kType] = 76;
    assert(stamp(std::span(record).subspan(kTag), MPO_POP_US, rules::outgoing(false)));
    assert(record[kTag] == kMagic && record[kTag + 1] == (MPO_POP_US | rules::kWideView | rules::kCrouchwalk));
    const std::uint8_t flags = record[kTag + 1] & ~kEdition;
    assert(translate(record, MPO_POP_JP) && record[kType] == kGeneric);
    rules::received(false, flags);
    assert(rules::others == (rules::kWideView | rules::kCrouchwalk) && rules::stock());

    // The host's own record, with its magic, allows extras or not.
    auto hosted = std::array<std::uint8_t, 0xe8>{};
    assert(stamp(std::span(hosted).subspan(kTag), MPO_PO_EU, 0, kHostMagic) && translate(hosted, MPO_PO_US));
    rules::received(true, 0u);
    assert(!rules::stock());
    rules::received(true, rules::kStock);
    assert(rules::stock());

    // A host follows its own setting and sends kStock with it.
    rules::stock_setting = true;
    assert(rules::outgoing(true) == rules::kStock && rules::stock());
    rules::stock_setting = false;
    assert(rules::outgoing(true) == (rules::kWideView | rules::kCrouchwalk) && !rules::stock());
    assert(!(rules::outgoing(false) & rules::kStock));

    // The lobby ends the game.
    rules::stage(false);
    assert(!rules::stock() && rules::others == 0u && !rules::hosting && !rules::host_allows);

    // A create request carries the host's rules in its padding; nothing else
    // the cipher sees changes.
    psprecomp::Runtime runtime;
    auto &memory = runtime.memory();
    psprecomp::AllegrexContext ctx{};
    constexpr std::uint32_t message = 0x08801000;
    rules::original_cipher = &unused_original;
    const auto encipher = [&](std::uint32_t command, std::uint32_t length, std::uint32_t mode) {
        std::array<std::uint8_t, 0x440> blank{};
        memory.copy_in(message, blank);
        memory.store32(message, command);
        memory.store32(message + 4, length);
        ctx.set_gpr(5, message);
        ctx.set_gpr(6, mode);
        rules::cipher(runtime, ctx);
        return memory.load32(message + 4);
    };
    assert(encipher(0x4310, 310, 0) == 312 && memory.load8(message + 0x24 + 310) == rules::kRoomMagic);
    assert(memory.load8(message + 0x24 + 311) == (rules::kWideView | rules::kCrouchwalk));
    rules::stock_setting = true;
    assert(encipher(0x4b10, 315, 0) == 317 && memory.load8(message + 0x24 + 316) == rules::kStock);
    rules::stock_setting = false;
    assert(encipher(0x4b10, 315, 1) == 315 && memory.load8(message + 0x24 + 315) == 0);  // decrypting
    assert(encipher(0x4320, 24, 0) == 24 && memory.load8(message + 0x24 + 24) == 0);     // a join
    rules::extras = nullptr;
}
} // namespace

int main(int argc, char **argv) {
    check_wire();
    check_rules();
    for (int i = 1; i < argc; ++i) {
        const auto filename = std::filesystem::path(argv[i]).filename().string();
        const bool plus = filename.starts_with("pop");
        const auto base = filename.starts_with("pop-jp-") ? 0x08b11600u :
                          filename.starts_with("pop-eu-") ? 0x08b15000u :
                          plus ? 0x08b10600u :
                          filename.starts_with("po-eu-") ? 0x08b7d000u : 0x08b72f00u;
        std::ifstream input(argv[i], std::ios::binary);
        auto bytes = std::vector<std::uint8_t>(std::istreambuf_iterator<char>(input), {});
        if (!mgs::match_soldiers::find_sites(base, bytes, plus)) {
            std::cerr << "No full match hook set in " << filename << '\n';
            return 1;
        }
    }
}
