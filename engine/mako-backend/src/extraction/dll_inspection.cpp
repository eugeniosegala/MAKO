/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mako-backend/dll_inspection.hpp"

#include "dll_reader.hpp"
#include "dxbc_translation.hpp"
#include "lsfg_shader_set.hpp"
#include "model_fingerprint.hpp"

#include <exception>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace {
    [[nodiscard]] mako::backend::ModelCompatibility inspectCapability(
            const std::function<void()>& inspect) {
        try {
            inspect();
            return {.compatible = true, .reason = {}};
        } catch (const std::exception& error) {
            return {.compatible = false, .reason = error.what()};
        }
    }

    // A model that loads but whose fingerprint cannot be formed is untested.
    template<typename Fingerprint>
    [[nodiscard]] bool tested(Fingerprint fingerprint) {
        try {
            return mako::backend::isTestedModel(fingerprint());
        } catch (const std::exception&) {
            return false;
        }
    }
}

mako::backend::ModelCompatibility mako::backend::inspectLsfgRegistry(
        const std::filesystem::path& dll, const bool fp16, const ls::LsfgModel model) {
    try {
        const auto archive = loadDllResourceArchive(dll);
        const auto shaders = loadLsfgShaderSet(*archive, dll, fp16, std::nullopt, model);
        return {.compatible = true, .reason = {},
            .tested = tested([&] {
                return model == ls::LsfgModel::Lsfg40
                    ? lsfg40ModelFingerprint(*archive)
                    : lsfgModelFingerprint(*archive, shaders.sourceLane);
            })};
    } catch (const std::exception& error) {
        return {.compatible = false, .reason = error.what()};
    }
}

mako::backend::ModelCompatibility mako::backend::inspectLs1Model(
        const std::filesystem::path& dll, const Ls1Mode mode, const float sharpness) {
    try {
        static_cast<void>(loadLs1ShaderSet(dll, mode, sharpness));
        const auto archive = loadDllResourceArchive(dll);
        return {.compatible = true, .reason = {}, .tested = tested([&] {
            return ls1ModelFingerprint(*archive, mode);
        })};
    } catch (const detail::TranslatorUnavailable& error) {
        return {.compatible = false, .reason = error.what(), .shadersNotAtFault = true};
    } catch (const std::exception& error) {
        // Translation can fail on the exact shaders MAKO was tested with, for
        // example with an old libvkd3d-shader; then the DLL is not at fault.
        bool knownShaders = false;
        try {
            knownShaders = ls1ShadersTested(*loadDllResourceArchive(dll), mode);
        } catch (const std::exception&) {
            // An unreadable DLL is not known to be the tested one.
        }
        return {.compatible = false, .reason = error.what(), .shadersNotAtFault = knownShaders};
    }
}

void mako::backend::primeLosslessDllArchive(const std::filesystem::path& dll) {
    const auto archive = loadDllResourceArchive(dll);
    for (const auto mode : {Ls1Mode::Quality, Ls1Mode::Performance}) {
        try {
            static_cast<void>(resolveLs1ModelResources(*archive, mode));
        } catch (const std::exception&) {
            // A DLL without this LS1 table is reported when LS1 is selected.
        }
    }
}

mako::backend::LosslessDllInspection mako::backend::inspectLosslessDll(
        const std::filesystem::path& dll) {
    const auto archive = loadDllResourceArchive(dll);
    const auto lsfg = [&archive, &dll](const bool fp16, const bool performance) {
        try {
            const auto shaders = loadLsfgShaderSet(*archive, dll, fp16, performance);
            if (fp16 && !shaders.fp16)
                return ModelCompatibility{.compatible = false,
                    .reason = "DirectX fallback uses FP32; FP16 is unavailable"};
            return ModelCompatibility{.compatible = true,
                .reason = shaders.convertedFp16Stages
                    ? "FP16 converted from FP32 shaders"
                    : (shaders.translated ? "DirectX translation (FP32)" : "")};
        } catch (const std::exception& error) {
            return ModelCompatibility{.compatible = false, .reason = error.what()};
        }
    };
    const auto ls1 = [&archive](const Ls1Mode mode) {
        return inspectCapability([&archive, mode] {
            static_cast<void>(resolveLs1ModelResources(*archive, mode));
        });
    };
    std::vector<ModelFingerprintStatus> fingerprints;
    const auto record = [&fingerprints](const auto& fingerprint) {
        try {
            const auto result = fingerprint();
            fingerprints.push_back({.lane = result.lane, .sha256 = result.sha256,
                .tested = isTestedModel(result)});
        } catch (const std::exception&) {
            // This DLL has no complete table for the lane.
        }
    };
    for (const auto lane : {LsfgLane::SpirvFp32, LsfgLane::SpirvFp16, LsfgLane::Dxbc})
        record([&] { return lsfgModelFingerprint(*archive, lane); });
    record([&] { return lsfg40ModelFingerprint(*archive); });
    for (const auto mode : {Ls1Mode::Quality, Ls1Mode::Performance})
        record([&] { return ls1ModelFingerprint(*archive, mode); });
    return {
        .fileSha256 = archive->fileSha256,
        .resourceLayoutSha256 = archive->resourceLayoutSha256,
        .fileSize = archive->fileSize,
        .resourceCount = archive->resources.size(),
        .lsfgFp32Quality = lsfg(false, false),
        .lsfgFp32Performance = lsfg(false, true),
        .lsfgFp16Quality = lsfg(true, false),
        .lsfgFp16Performance = lsfg(true, true),
        .lsfg40 = inspectCapability([&archive, &dll] {
            static_cast<void>(loadLsfgShaderSet(*archive, dll, false,
                std::nullopt, ls::LsfgModel::Lsfg40));
        }),
        .ls1Quality = ls1(Ls1Mode::Quality),
        .ls1Performance = ls1(Ls1Mode::Performance),
        .fingerprints = std::move(fingerprints),
    };
}
