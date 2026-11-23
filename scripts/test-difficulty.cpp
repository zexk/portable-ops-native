// c++ -std=c++20 -Icommon/host -Iportablekit/include -Iportablekit/host scripts/test-difficulty.cpp \
//     out/pop/portablekit/CMakeFiles/psprecomp_core.dir/src/*.o -ldl -o out/test-difficulty
#include "difficulty.hpp"

#include <cassert>

int main() {
    using namespace mgs::difficulty;
    psprecomp::Runtime runtime;
    auto &memory = runtime.memory();
    constexpr std::uint32_t link = 0x08801000, live = 0x08802000, snapshot = 0x08803000;
    at = {.link = link, .snapshot = link + 4, .snapshot_is_pointer = true, .plus = true};
    memory.store32(link, live);
    memory.store32(link + 4, snapshot);
    memory.store32(live + 0x48, 123);  // PO+ uses this word for a different purpose
    memory.store32(live + 0x50, 30);
    level = 3;

    mgs::presence::state.stage = "title";
    module_ready(runtime, "mgp_stage");
    assert(memory.load32(live + 0x50) == 30 && !active);

    mgs::presence::state.stage = "trneko0100";
    module_ready(runtime, "mgp_stage");
    assert(memory.load32(live + 0x50) == 50 && active);
    memory.store32(snapshot + 0x50, 50);  // engine's snapshot of the live bank
    keep_snapshot(runtime, 0);
    assert(memory.load32(snapshot + 0x50) == 30);
    memory.store32(live + 0x50, 30);  // engine's retry restore
    apply(memory);
    assert(memory.load32(live + 0x50) == 50);

    mgs::presence::state.stage = "briefing";
    module_ready(runtime, "mgp_stage");
    assert(memory.load32(live + 0x50) == 30 && !active);
    mgs::presence::state.stage = "n01";
    module_ready(runtime, "mgp_stage");
    assert(memory.load32(live + 0x50) == 30 && !active);

    mgs::presence::state.stage = "bossrush01pt";
    module_ready(runtime, "mgp_stage");
    assert(memory.load32(live + 0x50) == 50 && active);
    level = 0;
    apply(memory);
    assert(memory.load32(live + 0x50) == 30 && !active);
    assert(memory.load32(live + 0x48) == 123);

    at = {.link = link, .snapshot = snapshot};
    memory.store32(live + 0x48, 30);
    level = 1;
    mgs::presence::state.stage = "st01";
    module_ready(runtime, "mgp_stage");
    assert(memory.load32(live + 0x48) == 20 && memory.load32(live + 0x50) == 30);
    memory.store32(snapshot + 0x48, 20);
    keep_snapshot(runtime, 0);
    assert(memory.load32(snapshot + 0x48) == 30);
    mgs::presence::state.stage = "title";
    module_ready(runtime, "mgp_stage");
    assert(memory.load32(live + 0x48) == 30 && !active);
}
