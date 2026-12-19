/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "dll_reader.hpp"
#include "lossless_tested_models_generated.hpp"
#include "lsfg_shader_set.hpp"
#include "mako-backend/ls1.hpp"

#include <span>
#include <string>
#include <string_view>

namespace mako::backend {

    /// Content identity of the shaders one model lane consumes, independent of
    /// where the DLL stores its table. Never a compatibility decision: the
    /// structural checks decide support, this only says whether MAKO was
    /// tested with exactly these shaders.
    struct ModelFingerprint {
        std::string lane;
        std::string sha256;
    };

    [[nodiscard]] std::string_view lsfgLaneName(LsfgLane lane);
    [[nodiscard]] std::string_view ls1LaneName(Ls1Mode mode);

    /// Hash every stage of both modes. Throws ls::error when the lane's table
    /// does not resolve. Setup-time metadata only.
    [[nodiscard]] ModelFingerprint lsfgModelFingerprint(
        const DllResourceArchive& archive, LsfgLane lane);

    /// Hash all five sharpness variants of one LS1 mode, so the result does
    /// not depend on the selected sharpness.
    /// Hash the 32 LSFG 4.0 DirectX stages (lane "lsfg-4.0-dxbc").
    [[nodiscard]] ModelFingerprint lsfg40ModelFingerprint(const DllResourceArchive& archive);

    [[nodiscard]] ModelFingerprint ls1ModelFingerprint(
        const DllResourceArchive& archive, Ls1Mode mode);

    [[nodiscard]] bool isTestedModel(
        const ModelFingerprint& fingerprint,
        std::span<const detail::TestedLosslessModel> tested =
            detail::testedLosslessModels);

    /// Whether the DLL holds exactly the LS1 shaders MAKO was tested with for
    /// this mode. False, never an exception, when the table does not resolve.
    [[nodiscard]] bool ls1ShadersTested(
        const DllResourceArchive& archive, Ls1Mode mode,
        std::span<const detail::TestedLosslessModel> tested =
            detail::testedLosslessModels);

}
