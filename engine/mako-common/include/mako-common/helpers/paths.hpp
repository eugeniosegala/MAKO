/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ls {

    /// find the location of the Lossless.dll
    /// @returns the path to the DLL
    /// @throws ls::error if the DLL could not be found
    std::filesystem::path findShaderDll();

    /// Steam installation folders below $HOME, relative to it, in search
    /// order. MAKO Decky keeps the same list for Flatpak access.
    inline constexpr std::array<std::string_view, 7> steamRootFragments{
        ".local/share/Steam",
        ".steam/steam",
        ".steam/debian-installation",
        ".var/app/com.valvesoftware.Steam/.local/share/Steam",
        "snap/steam/common/.local/share/Steam",
        ".steam/root",
        ".var/app/com.valvesoftware.Steam/data/Steam",
    };

    /// Possible Steam installations: $XDG_DATA_HOME/Steam, then each
    /// steamRootFragments entry below $HOME. Includes missing folders.
    std::vector<std::filesystem::path> steamRootDirectories();

    /// The absolute library folders that a Steam installation's
    /// steamapps/libraryfolders.vdf lists, in file order. Empty when the file
    /// is missing, implausibly large or unreadable. Never throws.
    std::vector<std::filesystem::path> steamLibraryFolders(
        const std::filesystem::path& steamRoot);

    /// The Steam branch that installed this Lossless.dll, read from Lossless
    /// Scaling's app manifest in the same Steam library. "public" when the
    /// manifest names no branch; empty when the DLL is not in a Steam library
    /// or the manifest cannot be read. Never throws.
    std::optional<std::string> losslessScalingSteamBranch(
        const std::filesystem::path& dll);

    /// Resolve the locally installed MAKO FG package, or its explicit override.
    /// Loading validates availability; choosing LSFG never reads this package.
    std::filesystem::path makoFgPackagePath();
    /// CLI-only override. The layer uses the saved model choice explicitly.
    std::optional<std::filesystem::path> makoFgPackageOverride();

    /// The mako-fg-host that a module in `directory` starts, whether the module
    /// is the layer library or a tool in bin/: MAKO_FG_HOST when set, else the
    /// installed program. One 64-bit program in mako-fg/ beside the 64-bit
    /// Renderer library serves every game. Empty when it is not installed.
    std::optional<std::filesystem::path> makoFgHostProgram(
        const std::filesystem::path& directory);

    /// The shader cache that every mako-fg-host shares, whichever game starts it:
    /// $XDG_CACHE_HOME/mako-render/mako-fg, else ~/.cache/mako-render/mako-fg.
    /// Empty when neither base is an absolute path.
    std::optional<std::filesystem::path> makoFgShaderCachePath();

}
