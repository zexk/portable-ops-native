#pragma once

// Game > Discord status: show what the player is doing on their Discord
// profile ("Playing ...", the area or screen, time since launch). Off by
// default. Talks only to the Discord client running on this machine, through
// its local IPC socket ($XDG_RUNTIME_DIR/discord-ipc-N on Linux and macOS,
// \\.\pipe\discord-ipc-N on Windows): a handshake with the application id,
// then SET_ACTIVITY frames. Each frame is a little-endian u32 opcode and u32
// length, then JSON. Nothing is sent anywhere else, and no Discord SDK is
// needed. A missing or closed Discord is retried every 15 seconds.
//
// The text comes from presence.hpp's stage request.

#if defined(PORTABLEKIT_ANDROID_APP)
// Android apps cannot connect to the desktop Discord IPC service.
namespace mgs::discord {
inline void install(const char *, const char *) {}
inline void draw() {}
inline void reset() {}
}
#else
#include "install/user_data.hpp"
#include "presence.hpp"

#if defined(PORTABLEKIT_HAS_RENDERER)
#include "ui/widgets.hpp"
#endif

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <iostream>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace mgs::discord {

// What the profile shows for a stage: an area ("Supply Depot", with
// " (online)" for the online maps) or a screen; empty shows only the game.
inline std::string label(std::string_view stage) {
    const std::string_view area = presence::area(stage);
    if (!area.empty()) {
        if (stage.starts_with("trneko")) return "Infinity Mission - " + std::string(area);
        return std::string(area) + (presence::online(stage) ? " (online)" : "");
    }
    if (stage == "title") return "Title screen";
    if (stage == "briefing") return "Briefing";
    if (stage == "ending") return "Ending";
    if (stage.starts_with("bossrush")) return "Boss Rush";
    if (stage == "train_select" || stage == "train03" || stage == "train05" || stage == "train18")
        return "Training";
    if (stage == "apscan") return "Access Point Scan";
    if (stage == "gpstest") return "GPS Scan";
    if (stage == "addscvr") return "Ad Hoc Trade";
    if (stage == "ntmenu2") return presence::lobby.empty() ? "Online lobby" : "Online lobby - " + presence::lobby;
    if (stage == "cyberval2") return "Cyber-Survival";
    if (stage == "trade") return "Online Trade";
    if (stage == "frvsmenu" || stage == "gsmenu" || stage == "gsclimenu") return "Ad Hoc lobby";
    return {};
}

class Pipe {
public:
    ~Pipe() { close(); }
    bool open() {
        for (int n = 0; n < 10; ++n) {
#if defined(_WIN32)
            const std::string path = "\\\\.\\pipe\\discord-ipc-" + std::to_string(n);
            handle_ = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (handle_ != INVALID_HANDLE_VALUE) return true;
#else
            for (const char *variable : {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"}) {
                const char *dir = std::getenv(variable);
                if (!dir || !*dir) continue;
                // Discord itself, then its Flatpak and Snap packages.
                for (const char *sub : {"", "app/com.discordapp.Discord/", "snap.discord/"}) {
                    const std::string path = std::string(dir) + "/" + sub + "discord-ipc-" + std::to_string(n);
                    sockaddr_un address{};
                    if (path.size() >= sizeof(address.sun_path)) continue;
                    address.sun_family = AF_UNIX;
                    path.copy(address.sun_path, path.size());
                    fd_ = socket(AF_UNIX, SOCK_STREAM, 0);
                    if (fd_ >= 0 && connect(fd_, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0)
                        return true;
                    close();
                }
            }
#endif
        }
        return false;
    }
    void close() {
#if defined(_WIN32)
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
        handle_ = INVALID_HANDLE_VALUE;
#else
        if (fd_ >= 0) ::close(fd_);
        fd_ = -1;
#endif
    }
    bool send(std::uint32_t opcode, const std::string &json) {
        std::string frame(8, '\0');
        const auto length = static_cast<std::uint32_t>(json.size());
        for (int i = 0; i < 4; ++i) {
            frame[i] = static_cast<char>(opcode >> (8 * i));
            frame[4 + i] = static_cast<char>(length >> (8 * i));
        }
        frame += json;
#if defined(_WIN32)
        DWORD written = 0;
        if (!WriteFile(handle_, frame.data(), static_cast<DWORD>(frame.size()), &written, nullptr) ||
            written != frame.size())
            return false;
#else
        if (::send(fd_, frame.data(), frame.size(), MSG_NOSIGNAL) != static_cast<ssize_t>(frame.size())) return false;
#endif
        drain();
        return true;
    }

private:
    // Discord answers every frame; nothing here needs the answers, but they
    // must not pile up in the socket.
    void drain() {
        char buffer[4096];
#if defined(_WIN32)
        DWORD available = 0, got = 0;
        while (PeekNamedPipe(handle_, nullptr, 0, nullptr, &available, nullptr) && available > 0 &&
               ReadFile(handle_, buffer, sizeof(buffer), &got, nullptr) && got > 0) {
        }
#else
        while (recv(fd_, buffer, sizeof(buffer), MSG_DONTWAIT) > 0) {
        }
#endif
    }
#if defined(_WIN32)
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#else
    int fd_ = -1;
#endif
};

inline std::string escape(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        if (static_cast<unsigned char>(c) >= 0x20) out += c;
    }
    return out;
}

struct Worker {
    std::mutex mutex;
    std::condition_variable wake;
    std::string client_id;
    std::string image_key;
    std::string details;  // the label to show
    bool enabled = false;
    bool dirty = true;
    std::thread thread;
};
// Never destroyed: at exit the worker thread is still waiting on the
// condition variable, and destroying it then blocks forever (glibc waits for
// its waiters), which kept the process and its Discord status alive after
// the window closed. The socket closes with the process and Discord clears
// the status.
inline Worker &worker = *new Worker;

inline void run() {
    Pipe pipe;
    bool connected = false;
    std::uint64_t nonce = 0;
    const auto started = std::time(nullptr);
    auto next_try = std::chrono::steady_clock::now();
    std::unique_lock lock(worker.mutex);
    for (;;) {
        // While enabled, revisit the pipe even if the player stays on one screen.
        if (!worker.enabled) worker.wake.wait(lock, [] { return worker.dirty; });
        else worker.wake.wait_until(lock, next_try, [] { return worker.dirty; });
        const bool enabled = worker.enabled;
        const std::string details = worker.details, id = worker.client_id;
        worker.dirty = false;
        lock.unlock();
        if (!enabled) {
            pipe.close();
            connected = false;
            next_try = std::chrono::steady_clock::time_point{};  // switched on: connect at once
        } else {
            if (!connected && std::chrono::steady_clock::now() >= next_try) {
                connected = pipe.open() && pipe.send(0, "{\"v\":1,\"client_id\":\"" + id + "\"}");
                if (connected) std::cout << "[discord] connected" << std::endl;
                else pipe.close();
                next_try = std::chrono::steady_clock::now() + std::chrono::seconds(15);
            }
            if (connected) {
                std::string activity = "{\"timestamps\":{\"start\":" + std::to_string(started) + "}";
                if (!details.empty()) activity += ",\"details\":\"" + escape(details) + "\"";
                activity += ",\"assets\":{\"large_image\":\"" + escape(worker.image_key) + "\"}}";
                connected = pipe.send(1, "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" +
                                             std::to_string(
#if defined(_WIN32)
                                                 GetCurrentProcessId()
#else
                                                 getpid()
#endif
                                                     ) +
                                             ",\"activity\":" + activity + "},\"nonce\":\"" +
                                             std::to_string(++nonce) + "\"}");
                if (!connected) {
                    pipe.close();
                    std::cout << "[discord] disconnected" << std::endl;
                    next_try = std::chrono::steady_clock::now();
                }
            }
        }
        lock.lock();
        if (connected) next_try = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    }
}

inline void set_enabled(bool on) {
    {
        std::lock_guard lock(worker.mutex);
        worker.enabled = on;
        worker.dirty = true;
    }
    worker.wake.notify_one();
}

inline void on_stage(std::string_view stage) {
    {
        std::lock_guard lock(worker.mutex);
        worker.details = label(stage);
        worker.dirty = true;
    }
    worker.wake.notify_one();
}

inline void save() {
    try {
        const auto root = portablekit::install::user_data_directory();
        auto entries = portablekit::install::read_settings_file(root);
        std::unique_lock lock(worker.mutex);
        const bool on = worker.enabled;
        lock.unlock();
        entries["game.discord"] = on ? "1" : "0";
        portablekit::install::write_settings_file(root, entries);
    } catch (const std::exception &error) {
        std::cerr << "[discord] cannot save setting: " << error.what() << std::endl;
    }
}

// Starts the worker; `client_id` is the game's Discord application.
inline void install(std::string client_id, std::string image_key) {
    bool on = false;
    try {
        const auto entries = portablekit::install::read_settings_file(portablekit::install::user_data_directory());
        if (const auto found = entries.find("game.discord"); found != entries.end()) on = found->second == "1";
    } catch (const std::exception &) {
    }
    worker.client_id = std::move(client_id);
    worker.image_key = std::move(image_key);
    worker.enabled = on;
    presence::on_stage = &on_stage;
    worker.thread = std::thread(run);
    worker.thread.detach();
}

inline void reset() {
    set_enabled(false);
    save();
}

inline void draw() {
#if defined(PORTABLEKIT_HAS_RENDERER)
    using namespace portablekit::ui;
    bool on;
    {
        std::lock_guard lock(worker.mutex);
        on = worker.enabled;
    }
    if (toggle_row("Discord status", on,
                   {false, {}, "Show the area you are in on your Discord profile. Talks only to the Discord app "
                               "running on this computer."})) {
        set_enabled(!on);
        save();
    }
#endif
}
} // namespace mgs::discord
#endif
