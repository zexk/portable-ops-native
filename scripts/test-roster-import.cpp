// Link against the savedata_store, savedata_crypto, param_sfo, aes128,
// crypto_keys_builtin and tiny_aes objects from portablekit_savedata_tests.
#include "../common/host/roster_import.hpp"

#include <cassert>

int main(int argc, char **argv) {
    using namespace mgs::roster_import;
    std::vector<std::uint8_t> eu(size(MPO_PO_EU) + 8);
    std::copy_n(std::array<std::uint8_t, 4>{0xcd, 0x45, 0x5d, 0x45}.begin(), 4, eu.begin());
    eu[4] = 2;
    eu[kRoster] = 14;
    eu[kRoster + 4] = 16;
    eu[kRoster + 0xc] = 0x41;
    eu[kRoster + kRecord] = 11;
    eu[kRoster + kRecord + 4] = 11;
    eu[kRoster + kRecord + 0xc] = 0x41;
    auto damaged = eu;
    damaged.back() = 1;
    assert(!adapt(damaged, MPO_PO_EU, MPO_PO_US));
    assert(adapt(eu, MPO_PO_EU, MPO_PO_US));
    assert(eu.size() == size(MPO_PO_US) && eu[4] == 2);
    assert(eu[kRoster + 0xc] == 0x40 && eu[kRoster + kRecord + 0xc] == 0x41);

    for (int i = 1; i < argc; ++i) {
        const auto donor = read(argv[i], "ULES00645");
        assert(donor->files.game_name == "ULES00645" && donor->files.save_name == "001");
        assert(donor->contents.data.size() == size(MPO_PO_EU));
    }
}
