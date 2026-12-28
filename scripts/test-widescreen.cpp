// Exercise the real projection hook against a small, empty guest runtime.
// After building PortableKit's psprecomp_core in out/pk-tests, compile with
// -Iportablekit/include -Iportablekit/host and link its src/*.o core objects.
#include "../common/host/widescreen.hpp"

#include <bit>
#include <cassert>
#include <cmath>

const portablekit::input::Bindings &portablekit::input::default_bindings() {
    static const Bindings bindings{};
    return bindings;
}
std::string portablekit::settings::game_default_name() { return {}; }

portablekit::settings::Settings &portablekit::settings::current() {
    static Settings settings;
    return settings;
}

constexpr std::uint32_t view = 0x08800000;
constexpr mgs::WidescreenAddresses addresses{0x08801000, 0x08802000};
float observed_focal = 0, observed_scale = 0, observed_depth = 0;

int main() {
    psprecomp::Runtime runtime;
    auto &memory = runtime.memory();
    memory.store32(view + 0x1b0, 480);
    memory.store32(view + 0x1b4, 272);
    // A call to a registered hook returns control to the dispatcher. The
    // helper runs after the recompiled view builder has yielded.
    runtime.register_function(addresses.build_view, [](auto &rt, auto &ctx) {
        auto &mem = static_cast<psprecomp::Runtime &>(rt).memory();
        mem.store32(view + 0x1c8, std::bit_cast<std::uint32_t>(ctx.fpr[12]));
        ctx.gpr[16] = ctx.gpr[4];
        ctx.gpr[4] += 0x80u; // First projection destination, distinct from the view.
        ctx.fpr[13] = ctx.fpr[17] = 1.0f;
        ctx.pc = addresses.projection;
    }, "view");
    runtime.register_function(addresses.projection, [](auto &, auto &ctx) {
        observed_focal = ctx.fpr[12];
        observed_scale = ctx.fpr[13];
        observed_depth = ctx.fpr[17];
        ctx.pc = ctx.gpr[31];
    }, "projection");
    mgs::install_widescreen(runtime, addresses);
    const auto check = [&](float aspect, unsigned fov, float focal, float expected, float x) {
        mgs::view_aspect_frame(runtime, aspect);
        portablekit::settings::current().fov_percent = fov;
        psprecomp::AllegrexContext ctx{};
        ctx.gpr[4] = view;
        ctx.fpr[12] = focal;
        runtime.registered_function(addresses.build_view)(runtime, ctx);
        assert(ctx.pc == addresses.projection);
        for (auto offset : {0xB0u, 0xF4u, 0x144u, 0x194u}) {
            ctx.gpr[31] = addresses.build_view + offset;
            runtime.registered_function(ctx.pc)(runtime, ctx);
            assert(ctx.pc == ctx.gpr[31]);
            assert(std::fabs(observed_focal - expected) < 0.00001f);
            assert(std::fabs(observed_scale - x) < 0.00001f);
            assert(observed_depth == 1.0f);
            ctx.fpr[12] = std::bit_cast<float>(memory.load32(view + 0x1c8));
            assert(ctx.fpr[12] == focal);
            ctx.fpr[13] = ctx.fpr[17] = 1.0f;
            ctx.pc = addresses.projection;
        }
        ctx.gpr[31] = 0; // A caller outside the view builder.
        runtime.registered_function(ctx.pc)(runtime, ctx);
        assert(ctx.pc == 0 && observed_focal == focal && observed_scale == 1.0f && observed_depth == 1.0f);
    };
    constexpr float psp = 480.0f / 272;
    check(psp, 100, 2, 2, 1);
    check(1.6f, 100, 2, 2 * 1.6f / psp, psp / 1.6f); // 16:10 (Steam Deck) keeps the depth range.
    check(psp, 150, 2, 2 / 1.5f, 1); // Stock aspect must still permit FOV adjustment.
    check(psp, 150, 8, 8 / 1.5f, 1); // Relative aim zoom survives.
    check(21.0f / 9, 100, 2, 2, psp / (21.0f / 9));
    check(32.0f / 9, 100, 2, 2, psp / (32.0f / 9));
    check(4.0f / 3, 125, 2, 2 * (4.0f / 3) / psp / 1.25f, psp / (4.0f / 3));
    mgs::match_rules::in_game = true;
    check(psp, 150, 2, 2, 1); // Stock matches cap the FOV.
    mgs::match_rules::in_game = false;
    memory.store32(view + 0x1b0, 240);
    check(1.6f, 150, 2, 2, 1); // Subviews keep their original projection.
    memory.store32(view + 0x1b0, 480);
    memory.store32(view + 0x1b4, 136);
    check(1.6f, 150, 2, 2, 1);
    std::cout << "FOV, aspect, zoom, subview and projection depth checks passed\n";
}
