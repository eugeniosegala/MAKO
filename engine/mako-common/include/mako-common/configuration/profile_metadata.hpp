/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ls {

    /// MAKO Decky keeps each profile's friendly name in this version-1 JSON
    /// sidecar beside `conf.toml`, keyed by the TOML profile name. MAKO only
    /// reads `profiles.<name>.display_name`; Decky owns the file.
    inline constexpr const char* profileMetadataFileName = "profile-metadata.json";
    inline constexpr int profileMetadataVersion = 1;
    inline constexpr const char* defaultProfileName = "mako";
    inline constexpr const char* defaultProfileLabel = "Default";

    /// Profile name to display name.
    using ProfileDisplayNames = std::unordered_map<std::string, std::string>;

    /// Parse sidecar content. Malformed JSON, another version or a missing
    /// profiles object yields an empty map; entries without a non-empty
    /// string display name are skipped.
    [[nodiscard]] ProfileDisplayNames parseProfileDisplayNames(std::string_view content);

    /// Read the sidecar; a missing, unreadable, oversized or malformed file
    /// yields an empty map. Never throws.
    [[nodiscard]] ProfileDisplayNames readProfileDisplayNames(
        const std::filesystem::path& file) noexcept;

    /// The name people see for a profile: Decky's display name when one is
    /// stored, "Default" for the built-in profile, otherwise the TOML name.
    [[nodiscard]] std::string profileLabel(std::string_view name,
        const ProfileDisplayNames& names);

    /// Labels for a profile list. When several profiles share a label, each
    /// whose label is not its own TOML name, other than the built-in profile,
    /// adds that name in brackets, e.g. "Dolphin (game-3172004768)", so every
    /// row stays distinguishable. MAKO Decky's profile menu follows the same rule.
    [[nodiscard]] std::vector<std::string> profileListLabels(
        std::span<const std::string> profileNames, const ProfileDisplayNames& names);

    /// One profile's list label, judged against every profile the metadata
    /// names, so the MAKO Overlay matches the profile menus.
    [[nodiscard]] std::string profileListLabel(std::string_view name,
        const ProfileDisplayNames& names);

}
