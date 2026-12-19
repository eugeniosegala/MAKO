/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "mako-backend/ls1.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace mako::backend::detail {

    struct ShaderResourceContract {
        size_t sampledImages{0};
        size_t storageImages{0};
        size_t uniformBuffers{0};
        size_t samplers{0};

        [[nodiscard]] bool operator==(
            const ShaderResourceContract&) const = default;
    };

    struct LsfgShaderSpec {
        uint32_t logicalId{0};
        ShaderResourceContract contract;
    };

    /// One LSFG 4.0 stage at its canonical resource ID. Three stages read only
    /// their second sampler and leave register s0 undeclared: they still bind
    /// both samplers, but their declared interface omits the first.
    struct Lsfg40ShaderSpec {
        uint32_t resourceId{0};
        ShaderResourceContract contract;
        bool firstSamplerUnused{false};

        /// The interface the shader itself declares.
        [[nodiscard]] ShaderResourceContract declared() const {
            auto result = this->contract;
            if (this->firstSamplerUnused)
                result.samplers = 0;
            return result;
        }
    };

    struct Ls1ShaderSpec {
        uint32_t resourceId;
        ShaderResourceContract contract;
        uint32_t storageImageFormat;
    };

    struct Ls1ModelSpec {
        Ls1ShaderSpec reconstruction;
        Ls1ShaderSpec stage1;
        std::optional<Ls1ShaderSpec> stage2;
        std::optional<Ls1ShaderSpec> stage3;
    };

    [[nodiscard]] Ls1ModelSpec ls1ModelSpec(Ls1Mode mode, uint32_t variant);

    struct SpirvShaderInfo {
        bool declaresFloat16{false};
        bool exactBindings{false};
    };

    /// Validate only invariants required to consume a DXBC compute container.
    /// Unknown chunks and trailing vendor metadata are accepted.
    void validateDxbcComputeShader(
        std::span<const uint8_t> data, const std::string& sourceName
    );

    /// Check known SM5.0 reflection when available. Discovery requires it and
    /// an exact interface; canonical loading permits missing/unknown metadata
    /// and additional bindings, but never a contradictory required binding.
    void validateDxbcResourceBindings(
        std::span<const uint8_t> data,
        const ShaderResourceContract& required,
        const std::string& sourceName, bool discovery = true,
        uint32_t absentSamplerSlots = 0
    );

    /// Validate SPIR-V structure, a compute `main`, and the descriptor bindings
    /// MAKO will actually bind. Additional declarations are accepted and remain
    /// subject to Vulkan pipeline validation, avoiding brittle allowlisting.
    SpirvShaderInfo validateSpirvComputeShader(
        std::span<const uint8_t> data,
        const ShaderResourceContract& required,
        const std::string& sourceName
    );

    [[nodiscard]] uint32_t lsfgResourceId(
        uint32_t logicalId, bool fp16, bool performance
    );

    [[nodiscard]] uint32_t lsfgDxbcResourceId(uint32_t logicalId, bool performance);
    [[nodiscard]] uint32_t lsfgStorageImageFormat(uint32_t logicalId);

    [[nodiscard]] std::span<const LsfgShaderSpec> lsfgShaderSpecs(
        bool performance
    );

    /// The 32 LSFG 4.0 stages, resource IDs 401-432, in table order.
    [[nodiscard]] std::span<const Lsfg40ShaderSpec> lsfg40ShaderSpecs();

}
