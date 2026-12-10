#pragma once

// The engine's 3D view at the window's shape (Aspect: Fill).
//
// Read from the executable: one routine builds every view's matrices from the
// camera, a focal length (f12, 2 normally, more when zoomed) and the view's
// viewport (+0x1b0 width, +0x1b4 height, ints). Each projection is
// x = focal * k and y = focal * width / height, with k a 1.0 the routine loads
// from the executable's data; the routine stores the focal length at +0x1c8
// and builds the clip matrices the object cull tests against from the same
// projections. It hands each projection to one helper with k twice: as the
// x scale (f13) and as the near end of the depth range (f17). So the view is
// reshaped by scaling only f13 at the helper while the routine runs, and for
// a narrower picture by a shorter focal length: what is drawn and what is
// culled both widen. Changing the 1.0 itself moved the depth range too, and a
// k above 1 (any picture narrower than the PSP's, such as 16:10) clipped the
// scene away. Only full-screen views (480x272) are reshaped; the focal length
// the game reads back is left as it set it.
// The player's FOV percentage scales view width and height without changing
// relative aim zoom or the interface. 100% leaves the original view intact.

#include "match_rules.hpp"
#include "psprecomp/runtime.hpp"
#include "settings/settings.hpp"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <iostream>

namespace mgs {

struct WidescreenAddresses {
    std::uint32_t build_view;  // the view builder, called with the view in a0 and the focal length in f12
    std::uint32_t projection;  // the helper it calls with the x scale k in f13
};

struct WidescreenState {
    WidescreenAddresses addresses;
    psprecomp::Runtime::RecompiledFunction build_view = nullptr;
    psprecomp::Runtime::RecompiledFunction projection = nullptr;
    // What the helper multiplies k by while a full-screen view is built.
    float x_scale = 1.0f;
    // Width over height of the picture the game is drawn into.
    float aspect = 480.0f / 272.0f;
};
inline WidescreenState widescreen_state;

inline void build_view(psprecomp::CorpusRuntime &rt, psprecomp::AllegrexContext &ctx) {
    auto &memory = static_cast<psprecomp::Runtime &>(rt).memory();
    const std::uint32_t view = ctx.gpr[4];
    constexpr float kPspAspect = 480.0f / 272.0f;
    const float aspect = widescreen_state.aspect;
    const float wanted = static_cast<float>(portablekit::settings::current().fov_percent) / 100.0f;
    const float fov = match_rules::stock() ? std::min(wanted, 1.0f) : wanted;
    if ((aspect == kPspAspect && fov == 1.0f) ||
        memory.load32(view + 0x1b0u) != 480u || memory.load32(view + 0x1b4u) != 272u) {
        widescreen_state.build_view(rt, ctx);
        return;
    }
    // Wider: the same height, more to the sides. Narrower: the same width,
    // more above and below.
    const float focal = ctx.fpr[12];
    widescreen_state.x_scale = kPspAspect / aspect;
    ctx.fpr[12] = focal * std::min(1.0f, aspect / kPspAspect) / fov;
    widescreen_state.build_view(rt, ctx);
    widescreen_state.x_scale = 1.0f;
    memory.store32(view + 0x1c8u, std::bit_cast<std::uint32_t>(focal));
}

inline void projection(psprecomp::CorpusRuntime &rt, psprecomp::AllegrexContext &ctx) {
    ctx.fpr[13] *= widescreen_state.x_scale;
    widescreen_state.projection(rt, ctx);
}

inline void view_aspect_frame(psprecomp::Runtime &, float aspect) { widescreen_state.aspect = aspect; }

inline void install_widescreen(psprecomp::Runtime &runtime, WidescreenAddresses addresses) {
    const psprecomp::Runtime::RecompiledFunction original = runtime.registered_function(addresses.build_view);
    const psprecomp::Runtime::RecompiledFunction helper = runtime.registered_function(addresses.projection);
    if (original == nullptr || original == &build_view || helper == nullptr) return;
    widescreen_state.addresses = addresses;
    widescreen_state.build_view = original;
    widescreen_state.projection = helper;
    runtime.register_function(addresses.build_view, &build_view, "mgs_build_view");
    runtime.register_function(addresses.projection, &projection, "mgs_projection");
    std::cout << "[widescreen] views reshaped at 0x" << std::hex << addresses.build_view << std::dec << std::endl;
}

} // namespace mgs
