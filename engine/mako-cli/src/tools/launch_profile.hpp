/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <optional>
#include <string>
#include <vector>

namespace mako::cli::launch_profile {

    /// options for the "launch-profile" command
    struct Options {
        std::optional<std::string> config;
        /// the command the launcher is about to start
        std::vector<std::string> command;
    };

    /// Print the launch settings of the profile the command is predicted to
    /// match, one `key=value` line each, for launchers to apply before the
    /// game starts. No configuration or no match prints the defaults.
    /// @return 0 when the settings were printed, 1 for an invalid configuration
    int run(const Options& opts);

}
