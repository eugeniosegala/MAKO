/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mako-common/helpers/paths.hpp"
#include "mako-common/helpers/errors.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>
#include <vector>

namespace {
    // Steam app manifests are a few kilobytes; refuse anything implausible.
    constexpr std::uintmax_t maximumManifestBytes = 1U << 20U;
    constexpr std::string_view losslessScalingAppId = "993090";

    bool sameKey(const std::string_view left, const std::string_view right) {
        return std::ranges::equal(left, right, [](const char a, const char b) {
            return std::tolower(static_cast<unsigned char>(a)) ==
                std::tolower(static_cast<unsigned char>(b));
        });
    }

    struct LosslessManifest {
        std::optional<std::string> installDir;
        std::optional<std::string> mountedBranch;
        std::optional<std::string> userBranch;
        bool mountedConfig{false};
    };

    // Read only the AppState fields MAKO needs from a text KeyValues file:
    // quoted tokens, braces and // comments. Anything else is unreadable.
    std::optional<LosslessManifest> readLosslessManifest(const std::filesystem::path& path) {
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        if (error || size > maximumManifestBytes)
            return std::nullopt;
        std::ifstream stream(path, std::ios::binary);
        if (!stream)
            return std::nullopt;
        const std::string text{std::istreambuf_iterator<char>(stream), {}};

        LosslessManifest result;
        std::vector<std::string> sections;
        std::optional<std::string> key;
        size_t index = 0;
        while (index < text.size()) {
            const char character = text[index];
            if (std::isspace(static_cast<unsigned char>(character))) {
                ++index;
            } else if (character == '/' && index + 1 < text.size() && text[index + 1] == '/') {
                index = text.find('\n', index);
                if (index == std::string::npos) index = text.size();
            } else if (character == '{') {
                if (!key)
                    return std::nullopt;
                if (sections.size() == 1 && sameKey(*key, "MountedConfig"))
                    result.mountedConfig = true;
                sections.push_back(std::move(*key));
                key.reset();
                ++index;
            } else if (character == '}') {
                if (key || sections.empty())
                    return std::nullopt;
                sections.pop_back();
                ++index;
            } else if (character == '"') {
                std::string token;
                bool closed = false;
                for (++index; index < text.size();) {
                    const char next = text[index++];
                    if (next == '"') { closed = true; break; }
                    if (next == '\\' && index < text.size())
                        token.push_back(text[index++]);
                    else
                        token.push_back(next);
                }
                if (!closed)
                    return std::nullopt;
                if (!key) {
                    key = std::move(token);
                    continue;
                }
                if (!sections.empty() && sameKey(sections.front(), "AppState")) {
                    if (sections.size() == 1 && sameKey(*key, "appid") &&
                            token != losslessScalingAppId)
                        return std::nullopt;
                    if (sections.size() == 1 && sameKey(*key, "installdir"))
                        result.installDir = token;
                    if (sections.size() == 2 && sameKey(*key, "BetaKey")) {
                        if (sameKey(sections[1], "MountedConfig"))
                            result.mountedBranch = token;
                        else if (sameKey(sections[1], "UserConfig"))
                            result.userBranch = token;
                    }
                }
                key.reset();
            } else {
                return std::nullopt;
            }
        }
        if (key || !sections.empty())
            return std::nullopt;
        return result;
    }

    std::optional<std::string> branchBesideDll(const std::filesystem::path& dll) {
        // <library>/steamapps/common/<installdir>/Lossless.dll
        const auto installDir = dll.parent_path();
        const auto common = installDir.parent_path();
        if (installDir.filename().empty() || common.filename() != "common")
            return std::nullopt;
        const auto manifest = readLosslessManifest(
            common.parent_path() / "appmanifest_993090.acf");
        if (!manifest || (manifest->installDir &&
                *manifest->installDir != installDir.filename().string()))
            return std::nullopt;
        // MountedConfig describes the installed files; UserConfig the choice
        // that may still be downloading.
        auto branch = manifest->mountedConfig ? manifest->mountedBranch : manifest->userBranch;
        if (!branch || branch->empty())
            return std::string("public");
        const bool valid = branch->size() <= 64 && std::ranges::all_of(*branch, [](const char c) {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-';
        });
        return valid ? branch : std::nullopt;
    }
}

std::optional<std::string> ls::losslessScalingSteamBranch(const std::filesystem::path& dll) {
    try {
        if (auto branch = branchBesideDll(dll))
            return branch;
        // A configured path may reach the Steam library through a symlink.
        std::error_code error;
        const auto resolved = std::filesystem::weakly_canonical(dll, error);
        if (!error && resolved != dll)
            return branchBesideDll(resolved);
    } catch (const std::exception&) {
        // Branch detection is advisory and must never fail an inspection.
    }
    return std::nullopt;
}

std::filesystem::path ls::makoFgPackagePath() {
    std::filesystem::path path;
    if (const char* value = std::getenv("MAKO_FG_PACKAGE"); value && *value)
        path = value;
    else if (const char* data = std::getenv("XDG_DATA_HOME"); data && *data)
        path = std::filesystem::path(data) / "mako-render/models/mako-fg";
    else if (const char* home = std::getenv("HOME"); home && *home)
        path = std::filesystem::path(home) / ".local/share/mako-render/models/mako-fg";
    if (!path.is_absolute())
        throw ls::error("MAKO FG requires an absolute model package path");
    return path;
}

std::vector<std::filesystem::path> ls::steamRootDirectories() {
    std::vector<std::filesystem::path> roots;
    if (const char* data = std::getenv("XDG_DATA_HOME"); data && *data != '\0')
        roots.push_back(std::filesystem::path(data) / "Steam");
    if (const char* home = std::getenv("HOME"); home && *home != '\0')
        for (const auto fragment : steamRootFragments)
            roots.push_back(std::filesystem::path(home) / fragment);
    return roots;
}

std::vector<std::filesystem::path> ls::steamLibraryFolders(
        const std::filesystem::path& steamRoot) {
    std::vector<std::filesystem::path> folders;
    try {
        const auto file = steamRoot / "steamapps/libraryfolders.vdf";
        std::error_code error;
        const auto size = std::filesystem::file_size(file, error);
        if (error || size > maximumManifestBytes)
            return folders;
        std::ifstream stream(file, std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(stream), {}};
        // Each library block has a line such as: "path"  "/run/media/deck/SD".
        // VDF escapes backslashes and quotes inside values.
        constexpr std::string_view key = "\"path\"";
        for (auto at = text.find(key); at != std::string::npos; at = text.find(key, at)) {
            at += key.size();
            while (at < text.size() && (text[at] == ' ' || text[at] == '\t'))
                ++at;
            if (at >= text.size() || text[at] != '"')
                continue;
            std::string value;
            for (++at; at < text.size() && text[at] != '"' && text[at] != '\n'; ++at) {
                if (text[at] == '\\' && at + 1 < text.size())
                    ++at;
                value.push_back(text[at]);
            }
            if (!value.empty() && value.front() == '/')
                folders.emplace_back(value);
        }
    } catch (const std::exception&) {
        // A library list is advisory; the caller searches without it.
        folders.clear();
    }
    return folders;
}

std::filesystem::path ls::findShaderDll() {
    for (const auto& root : steamRootDirectories()) {
        auto full = root / "steamapps/common" / "Lossless Scaling" / "Lossless.dll";
        std::error_code error;
        if (std::filesystem::is_regular_file(full, error))
            return full;
    }

    // fallback to same directory
    auto local = std::filesystem::current_path() / "Lossless.dll";
    std::error_code error;
    if (std::filesystem::is_regular_file(local, error))
        return local;

    throw ls::error("unable to locate Lossless.dll, please set the path in the configuration");
}

std::optional<std::filesystem::path> ls::makoFgPackageOverride() {
    if (const char* value = std::getenv("MAKO_FG_PACKAGE"); value && *value)
        return makoFgPackagePath();
    return std::nullopt;
}

std::optional<std::filesystem::path> ls::makoFgHostProgram(const std::filesystem::path& directory) {
    if (const char* value = std::getenv("MAKO_FG_HOST"); value && *value)
        return std::filesystem::path(value);
    // lib/ beside a tool's bin/ or a native lib32/, and lib64/ above a Flatpak extension's lib/i386-linux-gnu/, come
    // first so that the 32-bit program an earlier build left in lib32/mako-fg/ cannot take over from the current one.
    // Then the module's own directory, and this build's library directory beside bin/, such as a distribution's lib64/.
    const std::filesystem::path candidates[]{
        directory.parent_path() / "lib/mako-fg/mako-fg-host",
        directory.parent_path().parent_path() / "lib64/mako-fg/mako-fg-host",
        directory / "mako-fg/mako-fg-host",
        (directory / MAKO_BINDIR_TO_LIBDIR / "mako-fg/mako-fg-host").lexically_normal(),
    };
    for (const auto& candidate : candidates) {
        std::error_code problem;
        if (std::filesystem::is_regular_file(candidate, problem))
            return candidate;
    }
    return std::nullopt;
}

std::optional<std::filesystem::path> ls::makoFgShaderCachePath() {
    // The XDG base directory rules ignore a relative XDG_CACHE_HOME.
    std::filesystem::path base;
    if (const char* cache = std::getenv("XDG_CACHE_HOME"); cache && *cache)
        base = cache;
    if (!base.is_absolute()) {
        const char* home = std::getenv("HOME");
        if (!home || !*home || !std::filesystem::path(home).is_absolute())
            return std::nullopt;
        base = std::filesystem::path(home) / ".cache";
    }
    return base / "mako-render" / "mako-fg";
}
