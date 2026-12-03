/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mako-common/helpers/paths.hpp"
#include "mako-common/helpers/errors.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <unistd.h>

int main() {
    const auto temporary = std::filesystem::temp_directory_path() /
        ("mako-dll-paths-" + std::to_string(::getpid()));
    const auto originalDirectory = std::filesystem::current_path();
    try {
        const auto home = temporary / "home";
        const auto xdg = temporary / "custom data";
        const auto current = temporary / "game";
        std::filesystem::create_directories(current);
        std::filesystem::current_path(current);
        ::setenv("HOME", home.c_str(), 1);
        ::setenv("XDG_DATA_HOME", xdg.c_str(), 1);
        const auto xdgDll = xdg /
            "Steam/steamapps/common/Lossless Scaling/Lossless.dll";
        const auto homeDll = home /
            ".local/share/Steam/steamapps/common/Lossless Scaling/Lossless.dll";
        const auto localDll = current / "Lossless.dll";
        const auto write = [](const std::filesystem::path& path) {
            std::filesystem::create_directories(path.parent_path());
            std::ofstream(path) << "synthetic discovery fixture, not a model";
        };
        const auto expect = [](const std::filesystem::path& path) {
            if (ls::findShaderDll() != path)
                throw std::runtime_error("DLL discovery chose the wrong candidate");
        };
        write(localDll);
        write(homeDll);
        write(xdgDll);
        expect(xdgDll);
        std::filesystem::remove(xdgDll);
        std::filesystem::create_directory(xdgDll);
        expect(homeDll); // A directory named Lossless.dll is not an input.
        std::filesystem::remove(homeDll);
        std::filesystem::create_symlink(temporary / "missing", homeDll);
        expect(localDll); // A stale installation does not suppress later paths.
        std::filesystem::remove(localDll);
        bool failed = false;
        try { static_cast<void>(ls::findShaderDll()); }
        catch (const ls::error&) { failed = true; }
        if (!failed) throw std::runtime_error("missing DLL was accepted");

        // The Steam branch comes from Lossless Scaling's manifest in the DLL's library.
        const auto library = temporary / "library/steamapps";
        const auto installed = library / "common/Lossless Scaling/Lossless.dll";
        const auto manifest = library / "appmanifest_993090.acf";
        write(installed);
        const auto writeManifest = [&](const std::string& text) {
            std::ofstream(manifest, std::ios::trunc) << text;
        };
        const auto expectBranch = [](const std::filesystem::path& dll,
                const std::optional<std::string>& expected, const char* what) {
            if (ls::losslessScalingSteamBranch(dll) != expected)
                throw std::runtime_error(std::string("Steam branch: ") + what);
        };
        expectBranch(installed, std::nullopt, "a missing manifest must be unknown");
        writeManifest(R"("AppState"
{
	"appid"		"993090"
	// Steam writes comments rarely, but they are valid KeyValues.
	"installdir"		"Lossless Scaling"
	"UserConfig" { "BetaKey" "lsfg-vk" }
	"MountedConfig" { "language" "english" "BetaKey" "lsfg-vk" }
})");
        expectBranch(installed, "lsfg-vk", "the mounted branch was not read");
        writeManifest(R"("AppState" { "appid" "993090" "installdir" "Lossless Scaling"
            "UserConfig" { "BetaKey" "lsfg-vk" } "MountedConfig" { "language" "english" } })");
        expectBranch(installed, "public",
            "a pending branch choice must not hide the installed public files");
        writeManifest(R"("AppState" { "appid" "993090" "installdir" "Lossless Scaling"
            "UserConfig" { "BetaKey" "beta" } })");
        expectBranch(installed, "beta", "the user branch was ignored without a mounted one");
        writeManifest(R"("AppState" { "appid" "993090" "installdir" "Lossless Scaling" })");
        expectBranch(installed, "public", "a manifest without a branch is the public branch");
        writeManifest(R"("AppState" { "appid" "993090" "installdir" "Lossless Scaling"
            "MountedConfig" { "BetaKey" "say \"hi\"" } })");
        expectBranch(installed, std::nullopt, "an implausible branch name was accepted");
        writeManifest(R"("AppState" { "appid" "993090" "installdir" "Other Folder"
            "MountedConfig" { "BetaKey" "lsfg-vk" } })");
        expectBranch(installed, std::nullopt, "a manifest for another folder was trusted");
        writeManifest(R"("AppState" { "appid" "1" "MountedConfig" { "BetaKey" "lsfg-vk" } })");
        expectBranch(installed, std::nullopt, "another app's manifest was trusted");
        writeManifest(R"("AppState" { "appid" "993090" "MountedConfig" { "BetaKey" "lsfg-vk )");
        expectBranch(installed, std::nullopt, "a truncated manifest was trusted");
        writeManifest(R"("AppState" { "MountedConfig" { "BetaKey" "lsfg-vk" } })");
        expectBranch(localDll, std::nullopt, "a DLL outside a Steam library has no branch");
        const auto linked = temporary / "linked Lossless Scaling";
        std::filesystem::create_directory_symlink(installed.parent_path(), linked);
        expectBranch(linked / "Lossless.dll", "lsfg-vk",
            "a configured path through a symlink lost its library");

        // Every MAKO FG program shares one shader cache under the XDG cache base.
        const auto cache = temporary / "custom cache";
        ::setenv("XDG_CACHE_HOME", cache.c_str(), 1);
        if (ls::makoFgShaderCachePath() != cache / "mako-render/mako-fg")
            throw std::runtime_error("the MAKO FG shader cache ignored XDG_CACHE_HOME");
        ::setenv("XDG_CACHE_HOME", "relative", 1);
        if (ls::makoFgShaderCachePath() != home / ".cache/mako-render/mako-fg")
            throw std::runtime_error("a relative XDG_CACHE_HOME was used");
        ::unsetenv("XDG_CACHE_HOME");
        if (ls::makoFgShaderCachePath() != home / ".cache/mako-render/mako-fg")
            throw std::runtime_error("the MAKO FG shader cache ignored HOME");
        ::unsetenv("HOME");
        if (ls::makoFgShaderCachePath())
            throw std::runtime_error("a MAKO FG shader cache was chosen without HOME");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        std::filesystem::current_path(originalDirectory);
        std::filesystem::remove_all(temporary);
        return 1;
    }
    std::filesystem::current_path(originalDirectory);
    std::filesystem::remove_all(temporary);
    return 0;
}
