/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "model_resources.hpp"
#include "mako-common/configuration/config.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace mako::backend {

    using TranslatedLsfgShaders = std::map<uint32_t, std::vector<uint8_t>>;

    /// The DLL resource table a shader set was read from. FP16
    /// conversion keeps the lane of its FP32 source.
    enum class LsfgLane : uint8_t {
        SpirvFp32,
        SpirvFp16,
        Dxbc,
    };

    struct LsfgShaderSet {
        ModelResourceSelection selection;
        bool fp16{false};
        std::shared_ptr<const TranslatedLsfgShaders> translated;
        size_t convertedFp16Stages{0};
        LsfgLane sourceLane{LsfgLane::SpirvFp32};

        [[nodiscard]] const std::vector<uint8_t>& resource(
            const DllResourceArchive& archive, uint32_t logicalId,
            bool performance) const;
    };

    /// Require the selected model and precision. Converter builds may
    /// convert a supported FP32 graph when native FP16 is absent. Both runtime
    /// and preflight use this setup-only owner; resources never leave memory.
    /// LSFG 4.0 translates its DirectX table (IDs 401-432, read through
    /// `resource(archive, id, false)`) and converts its reduced-precision stages
    /// for FP16; LSFG 3.1 never depends on it.
    [[nodiscard]] LsfgShaderSet loadLsfgShaderSet(
        const DllResourceArchive& archive, const std::filesystem::path& dll,
        bool fp16, std::optional<bool> performance = std::nullopt,
        ls::LsfgModel model = ls::LsfgModel::Lsfg31);

}
