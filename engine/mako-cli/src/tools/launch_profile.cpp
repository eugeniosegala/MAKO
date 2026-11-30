/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "launch_profile.hpp"
#include "mako-common/configuration/config.hpp"
#include "mako-common/configuration/detection.hpp"

#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>

using namespace mako::cli;

int launch_profile::run(const Options& opts) {
    bool antiLag = ls::GameConfDefaults::antiLag;
    // MAKO_ENV replaces conf.toml with one environment profile, which has no
    // launch settings.
    if (std::getenv("MAKO_ENV") == nullptr) {
        const std::filesystem::path path = opts.config
            ? std::filesystem::path(*opts.config) : ls::findConfigurationFile();
        std::error_code error;
        if (std::filesystem::exists(path, error)) {
            try {
                ls::ConfigFile config{path};
                // Profiles can keep separate AC and battery settings; use the
                // one the Renderer selects at startup.
                config.power_source = ls::detectPowerSource();
                if (const auto profile = ls::findLaunchProfile(
                        config, ls::identify(), opts.command))
                    antiLag = profile->anti_lag;
            } catch (const std::exception& e) {
                std::cerr << "mako-cli launch-profile: " << e.what() << '\n';
                return 1;
            }
        }
    }
    std::cout << "anti_lag=" << (antiLag ? 1 : 0) << '\n';
    return 0;
}
