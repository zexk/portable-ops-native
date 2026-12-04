// SDL loads libmain.so once. Each region has its own generated engine and
// hooks. Load only the matching one and hand SDL's thread to its entry point.
#include "install/user_data.hpp"
#include "psprecomp/sha256.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <dlfcn.h>
#include <filesystem>
#include <stdexcept>

namespace {
int region() {
    const char *root = SDL_GetAndroidInternalStoragePath();
    if (!root) throw std::runtime_error(SDL_GetError());
    namespace install = portablekit::install;
    const auto data = std::filesystem::path(root);
    const auto executable = data / install::kExecutableFile;
    if (std::filesystem::exists(executable) && !std::filesystem::exists(data / install::kSetupMarkerFile)) {
        const auto digest = psprecomp::sha256_file(executable);
        if (digest == PON_US_SHA) return 0;
        if (digest == PON_EU_SHA) return 1;
        if (digest == PON_JP_SHA) return 2;
    }
    const SDL_MessageBoxButtonData buttons[] = {{0, 0, "North America"}, {0, 1, "Europe"}, {0, 2, "Japan"}};
    SDL_MessageBoxData dialog{};
    dialog.flags = SDL_MESSAGEBOX_INFORMATION;
    dialog.title = "Disc setup";
    dialog.message = "Which region is your PSP disc?";
    dialog.numbuttons = 3;
    dialog.buttons = buttons;
    int selected = -1;
    if (!SDL_ShowMessageBox(&dialog, &selected)) throw std::runtime_error(SDL_GetError());
    return selected;
}
}

int main(int argc, char **argv) {
    try {
        const int selected = region();
        if (selected < 0 || selected > 2) return 0;
        constexpr const char *hosts[] = {"libgame_us.so", "libgame_eu.so", "libgame_jp.so"};
        Dl_info self{};
        if (!dladdr(reinterpret_cast<const void *>(&SDL_main), &self) || !self.dli_fname)
            throw std::runtime_error("Cannot locate the installed game libraries.");
        const auto path = std::filesystem::path(self.dli_fname).parent_path() / hosts[selected];
        void *game = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!game) throw std::runtime_error(dlerror());
        const auto start = reinterpret_cast<int (*)(int, char **)>(dlsym(game, "SDL_main"));
        if (!start) throw std::runtime_error(dlerror());
        return start(argc, argv);
    } catch (const std::exception &error) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Disc setup", error.what(), nullptr);
        return 1;
    }
}
