/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace ls {

    /// find the location of the Lossless.dll
    /// @returns the path to the DLL
    /// @throws ls::error if the DLL could not be found
    std::filesystem::path findShaderDll();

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
