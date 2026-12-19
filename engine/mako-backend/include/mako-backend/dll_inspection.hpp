/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "mako-backend/ls1.hpp"
#include "mako-common/configuration/config.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace mako::backend {

    struct ModelCompatibility {
        bool compatible{false};
        std::string reason;
        /// Set only for a compatible model: whether MAKO was tested with
        /// exactly these shaders. Untested shaders still load and run.
        std::optional<bool> tested;
        /// The failure is not caused by the DLL's shaders: no DirectX
        /// translator could be loaded, or translation failed on the exact
        /// shaders MAKO was tested with (for example with an old translator).
        /// Another Lossless Scaling build would not fix it.
        bool shadersNotAtFault{false};
    };

    /// The fingerprint of one model lane a DLL provides, for maintainers who
    /// add a tested build to engine/mako-backend/lossless-tested-models.json.
    struct ModelFingerprintStatus {
        std::string lane;
        std::string sha256;
        bool tested{false};
    };

    /// GPU-independent inspection of the model resources MAKO knows
    /// how to consume. Fingerprints identify content but never decide support.
    struct LosslessDllInspection {
        std::string fileSha256;
        std::string resourceLayoutSha256;
        uint64_t fileSize{0};
        size_t resourceCount{0};
        ModelCompatibility lsfgFp32Quality;
        ModelCompatibility lsfgFp32Performance;
        ModelCompatibility lsfgFp16Quality;
        ModelCompatibility lsfgFp16Performance;
        /// LSFG 4.0 at FP32; present from Lossless Scaling 3.3.
        ModelCompatibility lsfg40;
        ModelCompatibility ls1Quality;
        ModelCompatibility ls1Performance;
        std::vector<ModelFingerprintStatus> fingerprints;
    };

    [[nodiscard]] LosslessDllInspection inspectLosslessDll(
        const std::filesystem::path& dll
    );

    /// Parse, fingerprint and cache a DLL's resource archive and resolve its
    /// LS1 model tables, without translating or converting any shader, so a
    /// later LS1 selection does not hash the file inside presentation.
    /// @throws ls::error when the DLL cannot be read
    void primeLosslessDllArchive(const std::filesystem::path& dll);

    /// Inspect the complete runtime registry of the selected Lossless Scaling
    /// model at the selected precision, including DirectX translation only
    /// for FP32, without a Vulkan device or any LS1 model. Native SPIR-V
    /// inspection needs no translator.
    [[nodiscard]] ModelCompatibility inspectLsfgRegistry(
        const std::filesystem::path& dll, bool fp16,
        ls::LsfgModel model = ls::LsfgModel::Lsfg31
    );

    /// Load the selected LS1 model exactly as the Renderer does, then report
    /// whether MAKO was tested with that mode's shaders.
    [[nodiscard]] ModelCompatibility inspectLs1Model(
        const std::filesystem::path& dll, Ls1Mode mode, float sharpness
    );

}
