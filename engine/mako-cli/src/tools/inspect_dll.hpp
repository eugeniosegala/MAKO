/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "mako-backend/ls1.hpp"
#include "mako-common/configuration/config.hpp"

#include <filesystem>
#include <optional>

namespace mako::cli::inspect_dll {

    struct Options {
        std::filesystem::path dll;
        std::optional<backend::Ls1Mode> ls1Mode;
        float sharpness{0.8F};
        bool lsfg{false};
        bool allowFp16{true};
        /// With lsfg, the Lossless Scaling model to probe.
        ls::LsfgModel lsfgModel{ls::LsfgModel::Lsfg31};
    };

    int run(const Options& options);

}
