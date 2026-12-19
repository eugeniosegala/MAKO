/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "model_resource_validation.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace mako::backend::detail {

    [[nodiscard]] bool lsfgFp16ConversionAvailable();

    struct ConvertedFp16Shader {
        std::vector<uint8_t> bytes;
        bool hasHalfArithmetic{false};
    };

    /// Split a converted four-output shader into two modules, each writing
    /// one output pair (storage bindings 48-49, then 50-51). Each copy is the
    /// shader minus the other pair's writes; dead-code elimination then drops
    /// the arithmetic and descriptor loads that only fed them. Returns nothing
    /// when the module reads a storage image or its writes cannot be mapped,
    /// and always nothing without the FP16 conversion.
    [[nodiscard]] std::optional<std::array<std::vector<uint8_t>, 2>>
        splitConvertedImageWrites(std::span<const uint8_t> source);
    /// The same split into four modules, one per output (bindings 48-51).
    [[nodiscard]] std::optional<std::vector<std::vector<uint8_t>>>
        splitConvertedImageWritesPerOutput(std::span<const uint8_t> source);

    /// Setup-only conversion. Descriptor interfaces and image
    /// formats stay intact; float operations eligible for relaxation become
    /// explicit half arithmetic. Neither inputs nor outputs leave memory.
    [[nodiscard]] ConvertedFp16Shader convertLsfgShaderToFp16(
        std::span<const uint8_t> source, const ShaderResourceContract& contract,
        const std::string& sourceName);

}
