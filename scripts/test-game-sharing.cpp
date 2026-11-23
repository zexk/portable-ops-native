// c++ -std=c++20 -Icommon/host -Iportablekit/include -Iportablekit/host scripts/test-game-sharing.cpp \
//     out/po/portablekit/CMakeFiles/psprecomp_core.dir/src/*.o -ldl -o out/test-game-sharing
#include "boot_skip.hpp"

#include <cassert>

const char *portablekit::hle_extension::env(const char *) { return nullptr; }

int main() {
    using namespace mgs;
    psprecomp::Runtime runtime;
    psprecomp::AllegrexContext ctx{};
    boot_skip::original_call = +[](psprecomp::CorpusRuntime &, psprecomp::AllegrexContext &ctx) {
        ctx.set_gpr(2, ctx.gpr[4]);
    };

    for (auto sharing : {250u, 255u}) {
        boot_skip::at.game_sharing = sharing;
        boot_skip::at.free_vs = sharing - 2;
        presence::state.stage = "title";
        ctx.set_gpr(4, sharing);
        ctx.set_gpr(5, 0x08801000);
        boot_skip::call_procedure(runtime, ctx);
        assert(ctx.gpr[2] == sharing - 2);
        assert(ctx.gpr[5] == 0x08801000);

        ctx.set_gpr(4, sharing + 1);
        boot_skip::call_procedure(runtime, ctx);
        assert(ctx.gpr[2] == sharing + 1);

        presence::state.stage = "briefing";
        ctx.set_gpr(4, sharing);
        boot_skip::call_procedure(runtime, ctx);
        assert(ctx.gpr[2] == sharing);

        presence::state.stage = "title";
        boot_skip::at.game_sharing = 0;
        boot_skip::call_procedure(runtime, ctx);
        assert(ctx.gpr[2] == sharing);
    }
}
