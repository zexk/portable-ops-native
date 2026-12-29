#pragma once

// The engine's 3D view at the window's shape (Aspect: Fill).
//
// Read from the executable: one routine builds every view's matrices from the
// camera, a focal length (f12, 2 normally, more when zoomed) and the view's
// viewport (+0x1b0 width, +0x1b4 height, ints). Each projection is
// x = focal * k and y = focal * width / height. The builder passes the same
// 1.0 for k (f13) and the near end of the depth range (f17). Changing that
// constant clips the scene on narrower displays. Adjust f12 and f13 at the
// projection helper so drawing and culling agree, leaving f17 and the focal
// length the game reads back at +0x1c8 alone.
// The player's FOV percentage scales view width and height without changing
// relative aim zoom or the interface. 100% leaves the original view intact.

#include "hud.hpp"
#include "match_rules.hpp"
#include "psprecomp/runtime.hpp"
#include "settings/settings.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>

namespace mgs {

struct WidescreenAddresses {
    std::uint32_t build_view;  // the view builder, called with the view in a0 and the focal length in f12
    std::uint32_t projection;  // the helper it calls with the x scale k in f13
};

struct WidescreenState {
    WidescreenAddresses addresses;
    psprecomp::Runtime::RecompiledFunction projection = nullptr;
    // Width over height of the picture the game is drawn into.
    float aspect = 480.0f / 272.0f;
};
inline WidescreenState widescreen_state;

inline void projection(psprecomp::CorpusRuntime &rt, psprecomp::AllegrexContext &ctx) {
    // The builder yields to the dispatcher before this hook runs. In all
    // six editions, s0 holds the view at these four return addresses.
    const std::uint32_t caller = ctx.gpr[31] - widescreen_state.addresses.build_view;
    const std::uint32_t view = ctx.gpr[16];
    const auto &memory = static_cast<psprecomp::Runtime &>(rt).memory();
    constexpr float kPspAspect = 480.0f / 272.0f;
    const float aspect = widescreen_state.aspect;
    const float wanted = static_cast<float>(portablekit::settings::current().fov_percent) / 100.0f;
    const float fov = match_rules::stock() ? std::min(wanted, 1.0f) : wanted;
    if ((aspect != kPspAspect || fov != 1.0f) &&
        (caller == 0xB0u || caller == 0xF4u || caller == 0x144u || caller == 0x194u) &&
        memory.load32(view + 0x1b0u) == 480u && memory.load32(view + 0x1b4u) == 272u) {
        // Keep the height on wider screens and the width on narrower ones.
        ctx.fpr[12] *= std::min(1.0f, aspect / kPspAspect) / fov;
        ctx.fpr[13] *= kPspAspect / aspect;
    }
    widescreen_state.projection(rt, ctx);
}

inline void view_aspect_frame(psprecomp::Runtime &, float aspect) {
    widescreen_state.aspect = aspect;
    hud::begin_frame(aspect);
}

inline void install_widescreen(psprecomp::Runtime &runtime, WidescreenAddresses addresses) {
    const psprecomp::Runtime::RecompiledFunction helper = runtime.registered_function(addresses.projection);
    if (helper == nullptr || helper == &projection) return;
    widescreen_state.addresses = addresses;
    widescreen_state.projection = helper;
    runtime.register_function(addresses.projection, &projection, "mgs_projection");
    std::cout << "[widescreen] views reshaped at 0x" << std::hex << addresses.projection << std::dec << std::endl;
}

} // namespace mgs
