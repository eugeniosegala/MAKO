/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mako-common/configuration/detection.hpp"
#include "mako-common/configuration/config.hpp"
#include "launcher_exclusions_generated.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <unistd.h>
#include <utility>
#include <vector>

#include <sys/types.h>

using namespace ls;

namespace {
    constexpr char asciiLower(const char value) noexcept {
        return value >= 'A' && value <= 'Z'
            ? static_cast<char>(value + ('a' - 'A')) : value;
    }

    bool asciiEqual(const std::string_view left,
                    const std::string_view right) noexcept {
        return std::equal(left.begin(), left.end(), right.begin(), right.end(),
            [](const char a, const char b) { return asciiLower(a) == asciiLower(b); });
    }

    constexpr size_t kernelProcessNameLength = 15;

    std::string_view fileName(std::string_view path) noexcept {
        const auto separator = path.find_last_of("/\\");
        if (separator != std::string_view::npos)
            path.remove_prefix(separator + 1);
        return path;
    }

    // Wine names a process after its Windows executable, cut to the kernel's
    // 15-character limit. A game can rename its main thread and with it the
    // process; such names (Ryse: Son of Rome uses "Main") are shared between
    // unrelated games, so only Wine's executable-derived name selects a
    // profile. A process without a mapped Windows executable keeps its name.
    bool processNameIdentifiesExecutable(const Identification& id) noexcept {
        if (!id.wine_executable || id.wine_executable->empty())
            return true;
        return asciiEqual(id.process_name,
            fileName(*id.wine_executable).substr(0, kernelProcessNameLength));
    }
}

bool ls::isExcludedLauncher(const Identification& id) noexcept {
    // Launcher UI processes inherit the game's profile environment. Keep their
    // own presentation native and omit them from capture without denying their
    // child game. The registry also generates Decky's independent binding.
    // A mapped Windows executable is authoritative. Never inspect its parent
    // directory, command-line arguments, or mutable thread name.
    const std::string_view executable = fileName(id.wine_executable &&
            !id.wine_executable->empty()
        ? *id.wine_executable : id.executable);
    return std::any_of(detail::excludedWindowsLauncherExecutables.begin(),
        detail::excludedWindowsLauncherExecutables.end(),
        [&](const auto name) { return asciiEqual(executable, name); });
}

namespace {
    // try to match a profile by name
    std::optional<GameConf> matchByName(const std::vector<GameConf>& profiles, const std::string& id) {
        for (const auto& profile : profiles)
            if (profile.name == id)
                return profile;
        return std::nullopt;
    }
    // try to match a profile by id
    std::optional<GameConf> matchById(const std::vector<GameConf>& profiles, const std::string& id) {
        for (const auto& profile : profiles)
            for (const auto& activation : profile.active_in)
                if (id == activation)
                    return profile;
        return std::nullopt;
    }
    // try to match a profile by id
    std::optional<GameConf> matchEndsWithId(const std::vector<GameConf>& profiles, const std::string& id) {
        for (const auto& profile : profiles)
            for (const auto& activation : profile.active_in)
                if (id.ends_with(activation))
                    return profile;
        return std::nullopt;
    }
}

Identification ls::identify() {
    Identification id = identifyProcess("/proc/self");

    // fetch MAKO_PROFILE
    const char* override = std::getenv("MAKO_PROFILE");
    if (override && *override != '\0')
        id.override = std::string(override);

    // Decky's generated wrapper uses this only to keep an unknown game active
    // on the default profile. Unlike MAKO_PROFILE, process matching outranks it
    // so saving a game profile can take effect in the running process.
    const char* fallback = std::getenv("MAKO_PROFILE_FALLBACK");
    if (fallback && *fallback != '\0')
        id.fallback = std::string(fallback);

    const char* follow = std::getenv("MAKO_FOLLOW_CURRENT_PROFILE");
    id.follow_current_profile = follow && std::string_view(follow) == "1";

    return id;
}

Identification ls::identifyProcess(const std::filesystem::path& processDirectory) {
    Identification id{};

    // fetch process exe path
    std::array<char, 4096> buf{};
    const ssize_t len = readlink((processDirectory / "exe").c_str(), buf.data(), buf.size() - 1);
    if (len > 0) {
        buf.at(static_cast<size_t>(len)) = '\0';
        id.executable = std::string(buf.data());
    }

    // if running under wine, fetch the actual exe path
    if (id.executable.find("wine") != std::string::npos
        || id.executable.find("proton") != std::string::npos) {

        std::ifstream maps(processDirectory / "maps");
        std::string line;
        while (maps.is_open() && std::getline(maps, line)) {
            if (line.size() < 4 || !asciiEqual(
                    std::string_view(line).substr(line.size() - 4), ".exe"))
                continue;

            size_t pos = line.find_first_of('/');
            if (pos == std::string::npos) {
                pos = line.find_last_of(' ');
                if (pos == std::string::npos)
                    continue;
            }

            const std::string wine_executable = line.substr(pos);
            if (wine_executable.empty())
                continue;

            id.wine_executable = wine_executable;
            break;
        }
    }

    // fetch process name
    std::ifstream comm(processDirectory / "comm");
    if (comm.is_open()) {
        comm.read(buf.data(), buf.size() - 1);
        buf.at(static_cast<size_t>(comm.gcount())) = '\0';

        id.process_name = std::string(buf.data());
        if (!id.process_name.empty() && id.process_name.back() == '\n')
            id.process_name.pop_back();
    }

    return id;
}

std::optional<std::pair<IdentType, GameConf>> ls::findProfile(
        const ConfigFile& config, const Identification& id,
        const bool allowEnvironmentProfile) {
    if (isExcludedLauncher(id))
        return std::nullopt;

    const auto& profiles = config.profiles();

    // check for the environment option first
    if (allowEnvironmentProfile && std::getenv("MAKO_ENV") != nullptr)
        return std::make_pair(IdentType::OVERRIDE, profileForPowerSource(profiles.front(), config.power_source));

    // Streams follow ordinary saved selections through the existing watcher.
    // The launch override remains the fallback if the selection is unavailable.
    if (id.follow_current_profile && config.current_profile) {
        const auto profile = matchByName(profiles, *config.current_profile);
        if (profile)
            return std::make_pair(IdentType::OVERRIDE, profileForPowerSource(*profile, config.power_source));
    }

    // then override first
    if (id.override.has_value()) {
        const auto profile = matchByName(profiles, id.override.value());
        if (profile.has_value())
            return std::make_pair(IdentType::OVERRIDE, profileForPowerSource(profile.value(), config.power_source));
    }

    // then check executable
    const auto exe_profile = matchEndsWithId(profiles, id.executable);
    if (exe_profile.has_value())
        return std::make_pair(IdentType::EXECUTABLE, profileForPowerSource(exe_profile.value(), config.power_source));

    // if present, check wine executable next
    if (id.wine_executable.has_value()) {
        const auto wine_profile = matchEndsWithId(profiles, id.wine_executable.value());
        if (wine_profile.has_value())
            return std::make_pair(IdentType::WINE_EXECUTABLE, profileForPowerSource(wine_profile.value(), config.power_source));
    }

    // finally, fallback to process name
    if (!id.process_name.empty() && processNameIdentifiesExecutable(id)) {
        const auto proc_profile = matchById(profiles, id.process_name);
        if (proc_profile.has_value())
            return std::make_pair(IdentType::PROCESS_NAME, profileForPowerSource(proc_profile.value(), config.power_source));
    }

    // A fallback keeps the layer initialized before an unsaved game has an
    // active_in identity. A later configuration reload can then match the
    // captured executable/process and update the existing context in place.
    if (id.fallback.has_value()) {
        const auto profile = matchByName(profiles, id.fallback.value());
        if (profile.has_value())
            return std::make_pair(IdentType::FALLBACK, profileForPowerSource(profile.value(), config.power_source));
    }

    return std::nullopt;
}

std::optional<GameConf> ls::findLaunchProfile(const ConfigFile& config,
        const Identification& environment,
        const std::span<const std::string> arguments) {
    // Wrappers such as Steam's reaper and Proton precede the executable they
    // start, and the game's own options follow it, so search from the end.
    // Options are never executables; the Renderer compares only real paths.
    for (auto argument = arguments.rbegin(); argument != arguments.rend(); ++argument) {
        if (argument->empty() || argument->front() == '-')
            continue;
        Identification id = environment;
        id.fallback.reset();
        id.executable = *argument;
        const std::string_view name = fileName(*argument);
        // Wine names the process after its Windows executable.
        if (name.size() > 4 && asciiEqual(name.substr(name.size() - 4), ".exe"))
            id.wine_executable = *argument;
        else
            id.wine_executable.reset();
        id.process_name = std::string(name.substr(0, kernelProcessNameLength));
        if (const auto match = findProfile(config, id, false))
            return match->second;
    }

    Identification id = environment;
    id.executable.clear();
    id.wine_executable.reset();
    id.process_name.clear();
    if (const auto match = findProfile(config, id, false))
        return match->second;
    return std::nullopt;
}
