/* SPDX-License-Identifier: GPL-3.0-or-later */

// Link the real CLI parser to tool-entry probes so defaults and explicit
// precision choices can be checked without initializing Vulkan or a model.
#include "tools/benchmark.hpp"
#include "tools/debug.hpp"
#include "tools/inspect_dll.hpp"
#include "tools/launch_profile.hpp"
#include "tools/prepare_mako_fg.hpp"
#include "tools/quality.hpp"
#include "tools/validate.hpp"

#include <iostream>

namespace {
    int reportPrecision(const bool allowFp16) {
        std::cout << (allowFp16 ? "fp16-allowed" : "fp32") << '\n';
        return 0;
    }
}

namespace mako::cli {
    int benchmark::run(const Options& opts, i18n::Language) {
        if (opts.profile) {
            std::cout << "profile samples=" << opts.profile_samples << " warmup=" << opts.profile_warmup
                      << " hdr10=" << opts.profile_hdr10
                      << " reduced=" << opts.profile_hdr_reduced_precision << '\n';
            return 0;
        }
        return reportPrecision(opts.allow_fp16);
    }
    int debug::run(const Options& opts, i18n::Language) {
        return reportPrecision(opts.allow_fp16);
    }
    int quality::run(const Options& opts) {
        if (opts.input_pair) {
            std::cout << "input-pair=" << opts.input_pair->string()
                      << " interpolation=" << opts.interpolation << '\n';
        }
        return reportPrecision(opts.allow_fp16);
    }
    int quality::runCombined(const CombinedOptions& opts) {
        return reportPrecision(opts.allow_fp16);
    }

    int quality::runSpatial(const SpatialOptions& opts) { return reportPrecision(opts.allow_fp16); }
    int quality::runSpatialProfile(const SpatialProfileOptions& opts) { return reportPrecision(opts.allow_fp16); }
    int quality::runSynchronizationCanary(const SynchronizationCanaryOptions&) { return 2; }
    int inspect_dll::run(const Options& opts) {
        if (!opts.lsfg && !opts.ls1Mode)
            return 2;
        const int status = reportPrecision(opts.allowFp16);
        if (opts.lsfgModel != ls::LsfgModel::Lsfg31)
            std::cout << ls::lsfgModelName(opts.lsfgModel) << '\n';
        return status;
    }
    int validate::run(const Options&, i18n::Language) { return 2; }
    int launch_profile::run(const Options&) { return 2; }
    int prepare_mako_fg::run(const Options& opts) {
        std::cout << "prepare force=" << opts.force << " background=" << opts.background << '\n';
        return 0;
    }
}
