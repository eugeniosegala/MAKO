/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "tools/inspect_dll.hpp"
#include "mako-backend/dll_inspection.hpp"
#include "mako-common/helpers/paths.hpp"
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
    bool fp32Compatible = true;
    bool fp16Compatible = true;
    std::vector<bool> checkedPrecisions;
    std::vector<ls::LsfgModel> checkedLsfgModels;
    bool nextCompatible = false;
    bool ls1Compatible = true;
    std::vector<mako::backend::Ls1Mode> checkedLs1Modes;
    std::vector<float> checkedSharpness;
    std::optional<bool> tested = true;
    std::optional<std::string> steamBranch = "public";
    bool shadersNotAtFault = false;

    std::string expectedJson(const bool compatible, const std::optional<bool> isTested,
            const bool advised, const std::string& branch = "lsfg-vk") {
        std::string json = std::string("{\"schema_version\":1,\"compatible\":") +
            (compatible ? "true" : "false") + ",\"tested\":";
        json += isTested ? (*isTested ? "true" : "false") : "null";
        json += std::string(",\"branch_advice\":") + (advised ? "\"" + branch + "\"" : "null") + "}\n";
        return json;
    }
}

// Exercise the actual CLI protocol and precision policy without licensed data
// or Vulkan. Backend resource validation has its own synthetic archive tests.
namespace mako::backend {
    ModelCompatibility inspectLsfgRegistry(const std::filesystem::path&, bool fp16,
            const ls::LsfgModel model) {
        checkedPrecisions.push_back(fp16);
        checkedLsfgModels.push_back(model);
        const bool compatible = model == ls::LsfgModel::Lsfg40 ? nextCompatible
            : fp16 ? fp16Compatible : fp32Compatible;
        return {.compatible = compatible, .reason = {},
            .tested = compatible ? tested : std::nullopt};
    }
    LosslessDllInspection inspectLosslessDll(const std::filesystem::path&) {
        throw std::runtime_error("LSFG-only inspection must not inspect LS1");
    }
    ModelCompatibility inspectLs1Model(const std::filesystem::path&, Ls1Mode mode, float sharpness) {
        checkedLs1Modes.push_back(mode);
        checkedSharpness.push_back(sharpness);
        return {.compatible = ls1Compatible, .reason = {},
            .tested = ls1Compatible ? tested : std::nullopt,
            .shadersNotAtFault = !ls1Compatible && shadersNotAtFault};
    }
}

std::optional<std::string> ls::losslessScalingSteamBranch(const std::filesystem::path&) {
    return steamBranch;
}

int main() {
    for (const bool allowFp16 : {false, true})
        for (const bool fp32 : {false, true})
            for (const bool fp16 : {false, true}) {
                fp32Compatible = fp32;
                fp16Compatible = fp16;
                checkedPrecisions.clear();
                std::ostringstream output;
                auto* previous = std::cout.rdbuf(output.rdbuf());
                const int status = mako::cli::inspect_dll::run({
                    .dll = "synthetic", .lsfg = true, .allowFp16 = allowFp16,
                });
                std::cout.rdbuf(previous);
                const bool compatible = allowFp16 ? fp16 : fp32;
                const std::string expected = expectedJson(
                    compatible, compatible ? std::optional<bool>(true) : std::nullopt, !compatible);
                const std::vector<bool> expectedPrecisions = std::vector<bool>{allowFp16};
                if (status != (compatible ? 0 : 1) || output.str() != expected ||
                        checkedPrecisions != expectedPrecisions || !checkedLs1Modes.empty()) {
                    std::cerr << "LSFG inspection protocol or precision policy mismatch\n";
                    return 1;
                }
            }
    for (const auto mode : {mako::backend::Ls1Mode::Quality, mako::backend::Ls1Mode::Performance})
        for (const bool allowFp16 : {false, true})
            for (const bool compatible : {false, true}) {
                ls1Compatible = compatible;
                checkedPrecisions.clear();
                checkedLs1Modes.clear();
                checkedSharpness.clear();
                std::ostringstream output;
                auto* previous = std::cout.rdbuf(output.rdbuf());
                const int status = mako::cli::inspect_dll::run({
                    .dll = "synthetic", .ls1Mode = mode, .sharpness = 0.75F,
                    .allowFp16 = allowFp16,
                });
                std::cout.rdbuf(previous);
                const std::string expected = expectedJson(
                    compatible, compatible ? std::optional<bool>(true) : std::nullopt, !compatible);
                if (status != (compatible ? 0 : 1) || output.str() != expected ||
                        !checkedPrecisions.empty() ||
                        checkedLs1Modes != std::vector<mako::backend::Ls1Mode>{mode} ||
                        checkedSharpness != std::vector<float>{0.75F}) {
                    std::cerr << "LS1 inspection must ignore global precision and retain the selected model\n";
                    return 1;
                }
            }

    // Branch advice: suggest lsfg-vk for a failed or untested model unless the
    // DLL is known to be on lsfg-vk; an unknown branch still gets the advice.
    struct Case {
        bool compatible;
        std::optional<bool> tested;
        std::optional<std::string> branch;
        bool advised;
    };
    const std::vector<Case> cases{
        {true, true, "public", false},
        {true, false, "public", true},
        {false, std::nullopt, "public", true},
        {true, false, "lsfg-vk", false},
        {false, std::nullopt, "lsfg-vk", false},
        {true, false, std::nullopt, true},
        {false, std::nullopt, std::nullopt, true},
        {true, true, std::nullopt, false},
        {true, false, "beta", true},
    };
    for (const auto& entry : cases) {
        for (const bool lsfg : {true, false}) {
            fp32Compatible = entry.compatible;
            ls1Compatible = entry.compatible;
            tested = entry.tested;
            steamBranch = entry.branch;
            std::ostringstream output;
            auto* previous = std::cout.rdbuf(output.rdbuf());
            const int status = lsfg
                ? mako::cli::inspect_dll::run({.dll = "synthetic", .lsfg = true, .allowFp16 = false})
                : mako::cli::inspect_dll::run({.dll = "synthetic",
                    .ls1Mode = mako::backend::Ls1Mode::Quality, .sharpness = 0.5F});
            std::cout.rdbuf(previous);
            if (status != (entry.compatible ? 0 : 1) ||
                    output.str() != expectedJson(entry.compatible, entry.tested, entry.advised)) {
                std::cerr << "branch advice mismatch: " << output.str();
                return 1;
            }
        }
    }

    // A missing or old DirectX translator failing on the tested shaders is
    // not the DLL's fault, so no branch is suggested.
    ls1Compatible = false;
    shadersNotAtFault = true;
    steamBranch = "public";
    std::ostringstream output;
    auto* previous = std::cout.rdbuf(output.rdbuf());
    const int status = mako::cli::inspect_dll::run({.dll = "synthetic",
        .ls1Mode = mako::backend::Ls1Mode::Quality, .sharpness = 0.5F});
    std::cout.rdbuf(previous);
    if (status != 1 || output.str() != expectedJson(false, std::nullopt, false)) {
        std::cerr << "a failure not caused by the shaders must not suggest another branch\n";
        return 1;
    }

    // LSFG 4.0 reaches the inspector as the selected model. Only a missing
    // LSFG 4.0 suggests Lossless Scaling's default branch, never lsfg-vk,
    // and not when the DLL is already on the default branch.
    struct NextCase {
        bool compatible;
        std::optional<std::string> branch;
        bool advised;
    };
    for (const auto& entry : std::vector<NextCase>{
            {false, "lsfg-vk", true}, {false, std::nullopt, true}, {false, "beta", true},
            {false, "public", false}, {true, "lsfg-vk", false}, {true, "public", false}}) {
        for (const bool allowFp16 : {false, true}) {
            nextCompatible = entry.compatible;
            tested = entry.compatible ? std::optional<bool>(false) : std::nullopt;
            steamBranch = entry.branch;
            checkedLsfgModels.clear();
            std::ostringstream nextOutput;
            auto* restore = std::cout.rdbuf(nextOutput.rdbuf());
            const int nextStatus = mako::cli::inspect_dll::run({.dll = "synthetic", .lsfg = true,
                .allowFp16 = allowFp16, .lsfgModel = ls::LsfgModel::Lsfg40});
            std::cout.rdbuf(restore);
            if (nextStatus != (entry.compatible ? 0 : 1) ||
                    nextOutput.str() != expectedJson(entry.compatible, tested,
                        entry.advised, "public") ||
                    checkedLsfgModels != std::vector<ls::LsfgModel>{ls::LsfgModel::Lsfg40}) {
                std::cerr << "LSFG 4.0 inspection or branch advice mismatch: " << nextOutput.str();
                return 1;
            }
        }
    }
    return 0;
}
