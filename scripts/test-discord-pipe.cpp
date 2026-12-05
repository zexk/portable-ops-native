// Compile for Windows, then run with a timeout in an isolated Wine prefix.
#include "discord.hpp"

#include <cassert>
#include <string>
#include <utility>

namespace discord = mgs::discord;

static HANDLE serve() {
    const HANDLE pipe = CreateNamedPipeA("\\\\.\\pipe\\discord-ipc-0", PIPE_ACCESS_DUPLEX,
                                        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 4096, 4096, 0, nullptr);
    assert(pipe != INVALID_HANDLE_VALUE);
    return pipe;
}

static void receive(HANDLE pipe, char *data, DWORD size) {
    while (size) {
        DWORD read = 0;
        assert(ReadFile(pipe, data, size, &read, nullptr) && read > 0);
        data += read;
        size -= read;
    }
}

static std::string frame(HANDLE pipe, unsigned opcode) {
    unsigned header[2]{};
    receive(pipe, reinterpret_cast<char *>(header), sizeof header);
    assert(header[0] == opcode && header[1] < 4096);
    std::string payload(header[1], '\0');
    receive(pipe, payload.data(), header[1]);
    return payload;
}

static void handshake(HANDLE pipe, const char *details) {
    assert(ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED);
    assert(frame(pipe, 0) == "{\"v\":1,\"client_id\":\"123\"}");
    const std::string activity = frame(pipe, 1);
    assert(activity.find("\"large_image\":\"popn\"") != std::string::npos);
    assert(activity.find("\"cmd\":\"SET_ACTIVITY\"") != std::string::npos);
    assert(activity.find(std::string("\"details\":\"") + details + "\"") != std::string::npos);
}

int main() {
    HANDLE pipe = serve();
    discord::worker.client_id = "123";
    discord::worker.image_key = "popn";
    discord::on_stage("cyberval2");
    std::thread(discord::run).detach();
    discord::set_enabled(true);
    handshake(pipe, "Cyber-Survival");
    for (const auto &[stage, details] : {
             std::pair{"trneko0100", "Infinity Mission - Communications Base"},
             std::pair{"trneko2004", "Infinity Mission - Launch Control Room"},
             std::pair{"bossrush01pt", "Boss Rush"}, std::pair{"train_select", "Training"},
             std::pair{"apscan", "Access Point Scan"}, std::pair{"gpstest", "GPS Scan"},
             std::pair{"addscvr", "Ad Hoc Trade"}, std::pair{"n01", "Communications Base (online)"}}) {
        discord::on_stage(stage);
        assert(frame(pipe, 1).find(std::string("\"details\":\"") + details + "\"") != std::string::npos);
    }
    discord::on_stage("trneko2100");
    assert(frame(pipe, 1).find("\"details\"") == std::string::npos);
    discord::on_stage("ntmenu2");
    assert(frame(pipe, 1).find("\"details\":\"Online lobby\"") != std::string::npos);

    CloseHandle(pipe);
    pipe = serve();
    handshake(pipe, "Online lobby");
    discord::set_enabled(false);
    char byte;
    DWORD read = 0;
    assert(!ReadFile(pipe, &byte, 1, &read, nullptr) && GetLastError() == ERROR_BROKEN_PIPE);
    CloseHandle(pipe);
}
