/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mako-common/configuration/profile_metadata.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>
#include <unistd.h>

namespace {

void expect(const bool condition, const std::string_view message) {
    if (condition)
        return;
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
}

}

int main() {
    // The shape MAKO Decky writes: json.dumps(indent=2, sort_keys=True),
    // which escapes non-ASCII text.
    const std::string decky = R"({
  "profiles": {
    "Black-Mesa": {
      "captured_processes": ["bms.exe"],
      "display_name": "Black Mesa",
      "kind": "process",
      "steam_app_id": "362890"
    },
    "game-33230": {
      "captured_processes": [],
      "display_name": "Assassin's Creed II",
      "kind": "process",
      "steam_app_id": "33230"
    },
    "Pokemon": {
      "display_name": "Pokémon 🐟 \"Deep\"",
      "kind": "manual",
      "steam_app_id": null
    },
    "mako": {"captured_processes": [], "display_name": "Default", "kind": "default", "steam_app_id": null},
    "Unnamed": {"display_name": "", "kind": "manual"},
    "Numbered": {"display_name": 7}
  },
  "version": 1
}
)";
    const auto names = ls::parseProfileDisplayNames(decky);
    expect(names.size() == 4, "every non-empty string display name is read");
    expect(ls::profileLabel("Black-Mesa", names) == "Black Mesa" &&
            ls::profileLabel("game-33230", names) == "Assassin's Creed II",
        "Decky's friendly names replace TOML profile names");
    expect(ls::profileLabel("Pokemon", names) == "Pok\xC3\xA9mon \xF0\x9F\x90\x9F \"Deep\"",
        "escaped Unicode, surrogate pairs and quotes decode to UTF-8");
    expect(ls::profileLabel("mako", names) == "Default" && ls::profileLabel("mako", {}) == "Default",
        "the built-in profile reads Default with or without metadata");
    expect(ls::profileLabel("Unnamed", names) == "Unnamed" && ls::profileLabel("Numbered", names) == "Numbered" &&
            ls::profileLabel("Missing", names) == "Missing",
        "profiles without a usable display name keep their TOML name");

    {
        // Profiles sharing a friendly name stay distinguishable; a profile
        // already shown by its own name and the built-in Default stay plain.
        const ls::ProfileDisplayNames shared{{"game-1", "Dolphin"}, {"game-2", "Dolphin"},
            {"game-3", "Video"}, {"game-4", "Default"}, {"Solo", "Solo Game"}};
        const std::vector<std::string> profiles{"mako", "game-1", "game-2", "Video", "game-3", "game-4", "Solo"};
        const auto labels = ls::profileListLabels(profiles, shared);
        expect(labels == std::vector<std::string>{"Default", "Dolphin (game-1)", "Dolphin (game-2)", "Video",
                "Video (game-3)", "Default (game-4)", "Solo Game"},
            "duplicate labels gain the TOML name only where it differs");
        expect(ls::profileListLabels(std::vector<std::string>{"mako", "Black-Mesa"}, names) ==
                std::vector<std::string>{"Default", "Black Mesa"},
            "unique labels are unchanged");
        expect(ls::profileListLabel("game-2", shared) == "Dolphin (game-2)" &&
                ls::profileListLabel("Solo", shared) == "Solo Game" &&
                ls::profileListLabel("mako", shared) == "Default" &&
                ls::profileListLabel("Unlisted", shared) == "Unlisted",
            "one profile's label matches its row in the full list");
    }

    for (const std::string_view invalid : {
            std::string_view{""}, std::string_view{"[]"}, std::string_view{"{\"version\": 2, \"profiles\": {}}"},
            std::string_view{"{\"profiles\": {\"a\": {\"display_name\": \"A\"}}}"},
            std::string_view{"{\"version\": 1, \"profiles\": []}"},
            std::string_view{"{\"version\": 1, \"profiles\": {\"a\": {\"display_name\": \"A\"}}"},
            std::string_view{"{\"version\": 1, \"profiles\": {\"a\": {\"display_name\": \"A\\ud800\"}}}"},
            std::string_view{"{\"version\": 1, \"profiles\": {}} trailing"},
            std::string_view{"{\"version\": \"1\", \"profiles\": {}}"}})
        expect(ls::parseProfileDisplayNames(invalid).empty(), "malformed or unsupported metadata is ignored");
    std::string deep = "{\"version\": 1, \"profiles\": {\"a\": {\"x\": ";
    for (int index = 0; index < 200; ++index)
        deep += '[';
    expect(ls::parseProfileDisplayNames(deep).empty(), "deeply nested input is rejected without recursion overflow");

    const auto directory = std::filesystem::temp_directory_path() /
        ("mako-profile-metadata-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    const auto file = directory / ls::profileMetadataFileName;
    expect(ls::readProfileDisplayNames(file).empty(), "a missing sidecar yields no names");
    std::ofstream(file) << decky;
    expect(ls::profileLabel("Black-Mesa", ls::readProfileDisplayNames(file)) == "Black Mesa",
        "the sidecar is read from disk");
    std::ofstream(file) << "{ not json";
    expect(ls::readProfileDisplayNames(file).empty(), "an unreadable sidecar yields no names");
    expect(ls::readProfileDisplayNames(directory).empty(), "a directory is not read as a sidecar");
    std::filesystem::remove_all(directory);

    std::cout << "profile metadata tests passed\n";
    return 0;
}
