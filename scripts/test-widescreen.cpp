// Exercise the real projection hook against a small, empty guest runtime.
// After building PortableKit's psprecomp_core in out/pk-tests, compile with
// -Iportablekit/include -Iportablekit/host and link its src/*.o core objects.
#include "../common/host/widescreen.hpp"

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
float observed_focal = 0, observed_scale = 0, observed_depth = 0;

int main() {
    psprecomp::Runtime runtime;
    auto &memory = runtime.memory();
    psprecomp::AllegrexContext ctx{};
    ctx.gpr[4] = view;
    memory.store32(view + 0x1b0, 480);
    memory.store32(view + 0x1b4, 272);
    // The helper gets k (1.0) as the x scale in f13 and the depth range's near end in f17.
    mgs::widescreen_state.projection = [](auto &, auto &context) {
        observed_scale = context.fpr[13];
        observed_depth = context.fpr[17];
    };
    mgs::widescreen_state.build_view = [](auto &rt, auto &context) {
        auto &mem = static_cast<psprecomp::Runtime &>(rt).memory();
        observed_focal = context.fpr[12];
        mem.store32(view + 0x1c8, std::bit_cast<std::uint32_t>(context.fpr[12]));
        context.fpr[13] = context.fpr[17] = 1.0f;
        mgs::projection(rt, context);
    };
    const auto check = [&](float aspect, unsigned fov, float focal, float expected, float x) {
        mgs::widescreen_state.aspect = aspect;
        portablekit::settings::current().fov_percent = fov;
        ctx.fpr[12] = focal;
        mgs::build_view(runtime, ctx);
        assert(std::fabs(observed_focal - expected) < 0.00001f);
        assert(std::fabs(observed_scale - x) < 0.00001f);
        assert(observed_depth == 1.0f);
        assert(mgs::widescreen_state.x_scale == 1.0f);
        assert(std::bit_cast<float>(memory.load32(view + 0x1c8)) == focal);
    };
    constexpr float psp = 480.0f / 272;
    check(psp, 100, 2, 2, 1); // Stock aspect must still permit FOV adjustment.
    check(psp, 150, 2, 2 / 1.5f, 1);
    check(psp, 150, 8, 8 / 1.5f, 1); // Relative aim zoom survives.
    check(32.0f / 9, 100, 2, 2, psp / (32.0f / 9));
    check(1.6f, 100, 2, 2 * 1.6f / psp, psp / 1.6f); // 16:10 (Steam Deck) keeps the depth range.
    check(4.0f / 3, 125, 2, 2 * (4.0f / 3) / psp / 1.25f, psp / (4.0f / 3));
    memory.store32(view + 0x1b0, 240);
    check(psp, 150, 2, 2, 1); // Subviews keep their original projection.
    std::cout << "FOV, aspect, zoom, subview and projection restoration checks passed\n";
}
