// Exercise the projection and HUD hooks against a small, empty guest runtime.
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

void test_hud(psprecomp::Runtime &runtime) {
    namespace hud = mgs::hud;
    constexpr hud::Addresses at{0x08804000u, 0x08804100u, 0x08804200u};
    constexpr unsigned scissor = 0x08804300u, finish = 0x08804400u, node = 0x08804500u;
    constexpr unsigned stack = 0x08804600u, gu = 0x08804700u, list = 0x09E00000u;
    auto &memory = runtime.memory();
    memory.store32(at.handlers + 4 * 0x0C, scissor);
    memory.store32(at.handlers + 4 * 0x21, finish);
    memory.store32(at.gu, gu);
    memory.store32(gu + 4, list);
    memory.store32(stack, node);
    memory.store32(node + 0x2C, node + 0x40);
    const auto handler = [](psprecomp::CorpusRuntime &, psprecomp::AllegrexContext &ctx) { ctx.pc = ctx.gpr[31]; };
    runtime.register_function(scissor, handler, "scissor");
    runtime.register_function(finish, handler, "end");
    hud::install(runtime, at);
    mgs::view_aspect_frame(runtime, 32.0f / 9);
    const auto command = [&](unsigned pc, unsigned cmd, unsigned cursor) {
        psprecomp::AllegrexContext ctx{};
        ctx.pc = pc;
        ctx.gpr[4] = node + cmd;
        ctx.gpr[29] = stack;
        ctx.gpr[31] = at.dispatch_return;
        memory.store32(gu + 8, (list + cursor) | 0x40000000u);
        runtime.registered_function(pc)(runtime, ctx);
        assert(ctx.pc == at.dispatch_return);
    };
    const auto group = [&](unsigned order, unsigned start) {
        memory.store16(node + 0xA, order);
        command(scissor, 0x40, start);
        command(scissor, 0x50, start + 0x50);  // Clip inside a panel.
        command(finish, 0x60, start + 0x80);
    };
    memory.store32(node + 4, node + 0x80);
    memory.store16(node + 0x8A, 0xA1);
    memory.store32(node + 0xA8, 0x08804800u);
    group(0xA0, 0);
    group(0xAA, 0x100);
    group(0xE0, 0x180);
    group(0xE2, 0x200);
    group(0xF0, 0x280);
    group(0x96, 0x300);
    group(0xFD, 0x380);
    group(0xFE, 0x400);
    group(0xBB, 0x480);
    group(0xBC, 0x500);
    group(0xBD, 0x580);
    group(0xBE, 0x600);
    group(0xF8, 0x680);
    group(0xEC, 0x700);
    // Both games can append a fade after a flip, before submitting the HUD.
    mgs::view_aspect_frame(runtime, 32.0f / 9);
    group(0x64, 0x1000);
    // PO+ can flip twice before the GE draws the list.
    mgs::view_aspect_frame(runtime, 32.0f / 9);
    mgs::view_aspect_frame(runtime, 32.0f / 9);
    portablekit::gpu::DrawCall call{};
    call.through = true;
    const auto anchor = [&](unsigned offset, unsigned caller = 0) {
        call.command_address = list + offset;
        call.caller_address = caller ? list + caller : 0;
        return hud::overlay_anchor(call, memory);
    };
    assert(anchor(0x14) == 240.0f && anchor(0x7C) == anchor(0x14));
    assert(anchor(0x800, 0x84) == anchor(0x14));  // Sensor sublist.
    assert(!anchor(0x88) && !anchor(0x800, 0x88));
    assert(anchor(0x110) == 240.0f && anchor(0x180) == anchor(0x110));  // Name and gauges.
    assert(!anchor(0x1010));
    assert(!anchor(0x280) && !anchor(0x310));  // Fade and unclassified projected marker.
    assert(!anchor(0x390) && anchor(0x410) == 240.0f);  // PO+ stage title over the black fade.
    call.primitive = portablekit::gpu::PrimitiveType::Sprites;
    call.vertices.emplace_back().position = {0, 0};
    call.vertices.emplace_back().position = {480, 272};
    assert(!anchor(0x210) && !anchor(0x490) && !anchor(0x690));  // Full-screen shades.
    assert(!anchor(0x710));  // The defeat flash covers the window.
    call.vertices[1].position[1] = 12;
    assert(anchor(0x210) == 240.0f);  // Full-width panel parts still belong to their group.

    // The map backing shares a layer with the dimmer and textured hatch.
    call.vertices[0].position = {240, 8};
    call.vertices[1].position = {472, 264};
    assert(anchor(0x490) == 240.0f && anchor(0x510) == anchor(0x490));

    call.vertices[0].position = {8, 60};
    call.vertices[1].position = {471, 75};
    assert(anchor(0x710) == 240.0f);  // Back to Briefing on Mission Failed.

    call.vertices[0].position = {324, 248};
    call.vertices[1].position = {397, 263};
    assert(anchor(0x690) == 240.0f);  // Cancel button on the mission confirmation.

    call.primitive = portablekit::gpu::PrimitiveType::TriangleFan;
    call.texture.enabled = true;
    call.vertices[0].position = {0, 0};
    call.vertices[1].position = {480, 0};
    call.vertices.emplace_back().position = {480, 272};
    call.vertices.emplace_back().position = {0, 272};
    assert(!anchor(0x490) && anchor(0x590) == 240.0f && anchor(0x610) == 240.0f);

    mgs::view_aspect_frame(runtime, 32.0f / 9);
    assert(!anchor(0x110));  // The GE reuses these addresses.

    // A replacement list also retires undrawn groups, even if it starts later.
    group(0xAA, 0x10);
    mgs::view_aspect_frame(runtime, 32.0f / 9);
    memory.store32(gu + 4, list + 0x100);
    group(0x7F, 0x100);
    assert(!anchor(0x20));
    group(0xE4, 0x180);
    group(0xFB, 0x200);
    group(0xFC, 0x280);
    call.vertices[0].position[1] = 200;
    call.vertices[1].position[1] = 272;
    assert(anchor(0x190) == 240.0f);  // Full-width message box.
    call.primitive = portablekit::gpu::PrimitiveType::TriangleFan;
    assert(anchor(0x120) == 240.0f && anchor(0x1E8) == anchor(0x190));  // CALL band and portrait.
    assert(anchor(0x204) == 240.0f && anchor(0x27C) == anchor(0x204));  // Speech and outline.
    assert(anchor(0x284) == anchor(0x190) && anchor(0x2FC) == anchor(0x190));  // Dialogue inside E4.
}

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
    test_hud(runtime);
    std::cout << "FOV, aspect, zoom, subview, projection depth and HUD checks passed\n";
}
