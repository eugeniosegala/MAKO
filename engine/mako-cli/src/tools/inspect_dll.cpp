/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "inspect_dll.hpp"

#include "mako-backend/dll_inspection.hpp"
#include "mako-backend/ls1.hpp"
#include "mako-common/helpers/paths.hpp"

#include <cstdint>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

namespace {
    // The Lossless Scaling Steam branch to suggest when the selected model
    // fails its check or its shaders are untested. MAKO Decky and the Qt app
    // show this name; neither decides it. LSFG 3.1 points at the branch that
    // keeps the tested DLL; LSFG Next exists only in newer builds, so its
    // advice is Lossless Scaling's default branch.
    constexpr std::string_view recommendedBranch = "lsfg-vk";
    constexpr std::string_view defaultBranch = "public";

    void printStatus(const std::string& name,
            const mako::backend::ModelCompatibility& status) {
        std::cout << "  " << name << ": "
                  << (status.compatible ? "compatible" : "unsupported");
        if (!status.reason.empty())
            std::cout << " (" << status.reason << ')';
        std::cout << '\n';
    }

    [[nodiscard]] mako::backend::ModelCompatibility inspectTranslation(
            const std::filesystem::path& dll,
            const mako::backend::Ls1Mode mode) {
        for (uint32_t variant = 0; variant < 5U; ++variant) {
            auto status = mako::backend::inspectLs1Model(
                dll, mode, static_cast<float>(variant) / 4.0F);
            if (!status.compatible)
                return status;
        }
        return {.compatible = true, .reason = {}};
    }

    /// Advise the recommended branch unless the DLL is known to be on it. An
    /// unknown branch (a copied or custom DLL, an unreadable manifest) still
    /// gets the advice; the apps word it so it reads correctly either way.
    /// No advice when the shaders are not at fault: a missing translator, or a
    /// translation failure on the exact shaders MAKO was tested with.
    [[nodiscard]] std::optional<std::string_view> branchAdvice(
            const std::filesystem::path& dll,
            const mako::backend::ModelCompatibility& status,
            const ls::LsfgModel model) {
        if (model == ls::LsfgModel::Next) {
            // An untested LSFG Next is already in a newer build; only a
            // missing one can come from leaving a beta branch.
            if (status.compatible || ls::losslessScalingSteamBranch(dll) == defaultBranch)
                return std::nullopt;
            return defaultBranch;
        }
        if (status.compatible ? status.tested.value_or(true) : status.shadersNotAtFault)
            return std::nullopt;
        if (ls::losslessScalingSteamBranch(dll) == recommendedBranch)
            return std::nullopt;
        return recommendedBranch;
    }

    int report(const std::filesystem::path& dll,
            const mako::backend::ModelCompatibility& status,
            const ls::LsfgModel model = ls::LsfgModel::Lsfg31) {
        const auto advice = branchAdvice(dll, status, model);
        // Schema 1 consumers read only schema_version and compatible; tested
        // and branch_advice are additive and null when they do not apply.
        std::cout << "{\"schema_version\":1,\"compatible\":"
                  << (status.compatible ? "true" : "false") << ",\"tested\":"
                  << (status.tested ? (*status.tested ? "true" : "false") : "null")
                  << ",\"branch_advice\":";
        if (advice)
            std::cout << '"' << *advice << '"';
        else
            std::cout << "null";
        std::cout << "}\n";
        return status.compatible ? 0 : 1;
    }
}

int mako::cli::inspect_dll::run(const Options& options) {
    if (options.lsfg) {
        const auto selected = mako::backend::inspectLsfgRegistry(
            options.dll, options.allowFp16, options.lsfgModel);
        if (!selected.compatible)
            std::cerr << "MAKO Renderer: " << ls::lsfgModelLabel(options.lsfgModel)
                      << " availability inspection failed: "
                      << selected.reason << '\n';
        return report(options.dll, selected, options.lsfgModel);
    }
    if (options.ls1Mode) {
        // Use exactly the runtime loader and selected sharpness variant. An
        // unrelated LSFG family or LS1 variant must not veto this selection.
        // Only status leaves the process; no licensed payload is serialized.
        const auto selected = mako::backend::inspectLs1Model(
            options.dll, *options.ls1Mode, options.sharpness);
        if (!selected.compatible)
            std::cerr << "MAKO Renderer: LS1 availability inspection failed: "
                      << selected.reason << '\n';
        return report(options.dll, selected);
    }
    try {
        const auto inspection = mako::backend::inspectLosslessDll(options.dll);
        const auto qualityTranslation = inspectTranslation(
            options.dll, mako::backend::Ls1Mode::Quality
        );
        const auto performanceTranslation = inspectTranslation(
            options.dll, mako::backend::Ls1Mode::Performance
        );
        const auto branch = ls::losslessScalingSteamBranch(options.dll);
        std::cout << "MAKO model DLL inspection\n"
                  << "  dll_sha256: " << inspection.fileSha256 << '\n'
                  << "  resource_layout_sha256: "
                  << inspection.resourceLayoutSha256 << '\n'
                  << "  file_size: " << inspection.fileSize << '\n'
                  << "  resource_count: " << inspection.resourceCount << '\n'
                  << "  steam_branch: " << branch.value_or("unknown") << '\n';
        printStatus("LSFG 3.1 FP32 Quality", inspection.lsfgFp32Quality);
        printStatus("LSFG 3.1 FP32 Performance", inspection.lsfgFp32Performance);
        printStatus("LSFG 3.1 FP16 Quality", inspection.lsfgFp16Quality);
        printStatus("LSFG 3.1 FP16 Performance", inspection.lsfgFp16Performance);
        printStatus("LSFG Next", inspection.lsfgNext);
        printStatus("LS1 Quality resources", inspection.ls1Quality);
        printStatus("LS1 Performance resources", inspection.ls1Performance);
        printStatus("LS1 Quality translation", qualityTranslation);
        printStatus("LS1 Performance translation", performanceTranslation);
        // Fingerprints are digests of the shaders MAKO consumes, never their
        // contents; maintainers copy them into lossless-tested-models.json.
        for (const auto& fingerprint : inspection.fingerprints)
            std::cout << "  fingerprint " << fingerprint.lane << ": "
                      << fingerprint.sha256 << " ("
                      << (fingerprint.tested ? "tested" : "untested") << ")\n";

        const bool coreCompatible =
            inspection.lsfgFp32Quality.compatible &&
            inspection.lsfgFp32Performance.compatible &&
            inspection.ls1Quality.compatible &&
            inspection.ls1Performance.compatible &&
            qualityTranslation.compatible && performanceTranslation.compatible;
        std::cout << "  result: "
                  << (coreCompatible ? "compatible" : "partially compatible")
                  << '\n';
        return coreCompatible ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "MAKO model DLL inspection failed: " << error.what() << '\n';
        return 1;
    }
}
