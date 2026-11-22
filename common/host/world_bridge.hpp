// Read-only, env-gated world-state bridge for the GCL sandbox renderer.
//
// MGSPO_WORLD_BRIDGE=1 (or MGSPOP_WORLD_BRIDGE=1) sends one JSON line per
// presented frame to 127.0.0.1:9999 by default. The sandbox's `gclvm.live
// --udp` reads exactly that protocol. Nothing is installed, allocated or sent
// unless the variable is set, and no guest memory is ever written.
//
// PO NA ULUS-10202 1.02 field offsets; PO+ shares them except where its own
// profile supplies a different player pointer (the soldier byte differs).
// Recorded from docs/portable-ops/feature-hooks.md and
// tools/portable-ops/locomotion.py, build ca700ea5.

#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <bit>
#include <cmath>
#include <string>

#include "portablekit/hle_extension.hpp"
#include "psprecomp/runtime.hpp"

#if defined(__unix__) || defined(__APPLE__)
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace mgs::world_bridge {

struct State {
    bool enabled = false;
    std::uint32_t player_pointer = 0u;
    std::uint64_t frames = 0;
#if defined(__unix__) || defined(__APPLE__)
    int fd = -1;
    sockaddr_in target{};
#endif
};

inline State state;

inline void install(psprecomp::Runtime &, std::uint32_t player_pointer) {
#if defined(__unix__) || defined(__APPLE__)
    if (portablekit::hle_extension::env("WORLD_BRIDGE") == nullptr) return;
    const char *port_text = portablekit::hle_extension::env("WORLD_BRIDGE_PORT");
    int port = 9999;
    if (port_text != nullptr && *port_text != '\0') {
        try {
            port = std::stoi(port_text);
        } catch (...) {
            port = 9999;
        }
    }
    int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return;
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    state.target = {};
    state.target.sin_family = AF_INET;
    state.target.sin_port = htons(static_cast<std::uint16_t>(port));
    inet_pton(AF_INET, "127.0.0.1", &state.target.sin_addr);
    state.fd = fd;
    state.player_pointer = player_pointer;
    state.enabled = true;
    std::printf("[world-bridge] player state -> UDP 127.0.0.1:%d\n", port);
    std::fflush(stdout);
#else
    (void)player_pointer;
#endif
}

inline void frame(psprecomp::Runtime &runtime) {
    if (!state.enabled) return;
    auto &memory = runtime.memory();
    const std::uint32_t player = memory.load32(state.player_pointer);
    if (!memory.contains(player, 0xc00u)) return;

    const auto f32 = [&](std::uint32_t at) {
        const float value = std::bit_cast<float>(memory.load32(at));
        return std::isfinite(value) ? value : 0.0f;
    };
    const auto s16 = [&](std::uint32_t at) {
        return static_cast<int>(static_cast<std::int16_t>(memory.load16(at)));
    };

    const std::uint32_t motion = memory.load32(player + 0x1e8u);
    std::uint32_t clip = 0u, archive = 0u, upper_clip = 0u;
    if (memory.contains(motion, 0xd0u)) {
        const std::uint32_t channel = memory.load32(motion + 4u);
        if (memory.contains(channel, 0xc8u)) {
            clip = memory.load32(channel);
            archive = memory.load32(channel + 0x48u);
            upper_clip = memory.load32(channel + 0x80u);
        }
    }

    const double turn = static_cast<double>(s16(player + 0x734u)) * 360.0 / 65536.0;
    char line[512];
    const int n = std::snprintf(line, sizeof(line),
        "{\"type\":\"player\",\"frame\":%llu,\"position\":[%.4f,%.4f,%.4f],"
        "\"rotation\":%.3f,\"head\":%u,\"body_yaw\":%d,"
        "\"motion\":%u,\"archive\":%u,\"upper\":%u,"
        "\"held\":%u,\"pressed\":%u,\"pad\":%u}\n",
        static_cast<unsigned long long>(state.frames++),
        f32(player + 0x100u), f32(player + 0x104u), f32(player + 0x108u),
        turn, memory.load32(player + 0x130u) >> 16, s16(player + 0x13au),
        clip, archive, upper_clip,
        memory.load16(player + 0x724u), memory.load16(player + 0x728u),
        memory.load32(player + 0x720u));
#if defined(__unix__) || defined(__APPLE__)
    if (n > 0 && state.fd >= 0)
        ::sendto(state.fd, line, static_cast<std::size_t>(n), 0,
                 reinterpret_cast<const sockaddr *>(&state.target), sizeof(state.target));
#endif
}

} // namespace mgs::world_bridge
