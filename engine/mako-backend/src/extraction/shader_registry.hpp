/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "mako-common/configuration/config.hpp"
#include "mako-common/vulkan/shader.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace mako::backend {

    struct DllResourceArchive;

    /// shader collection struct
    struct Shaders {
        std::array<vk::Shader, 4> alpha;
        std::array<vk::Shader, 5> beta;
        std::array<vk::Shader, 5> gamma;
        std::array<vk::Shader, 10> delta;
    };

    /// LSFG 3.1's stages for both of its modes.
    struct Lsfg31Shaders {
        vk::Shader mipmaps;
        vk::Shader generate, generate_hdr;
        std::vector<uint8_t> generate_pq_packed_source;
        Shaders quality;
        Shaders performance;

        [[nodiscard]] vk::Shader packedPqShader(const vk::Vulkan& vk) const;
    };

    /// shader registry struct: the selected model's stages and MAKO's own
    /// colour conversions. Only the selected model is translated.
    struct ShaderRegistry {
        std::optional<Lsfg31Shaders> lsfg31Stages;
        std::vector<vk::Shader> lsfg40Stages; //!< resources 401-432, in order
        vk::Shader hdr10_pq_to_scrgb;
        vk::Shader scrgb_to_hdr10_pq;
        std::optional<vk::Shader> scrgb_to_hdr10_pq_packed;

        bool is_fp16; //!< whether the fp16 shader variants were loaded
        ls::LsfgModel model{ls::LsfgModel::Lsfg31};

        [[nodiscard]] const Lsfg31Shaders& lsfg31() const;
        /// The LSFG 4.0 stage with this resource ID (401-432).
        [[nodiscard]] const vk::Shader& lsfg40(uint32_t resourceId) const;
    };

    /// build a shader registry from resources
    /// @param vk Vulkan instance
    /// @param fp16 whether to load fp16 variants
    /// @param archive immutable model DLL archive
    /// @param model Lossless Scaling model whose stages are loaded
    /// @return constructed shader registry
    /// @throws ls::error if shaders are missing
    /// @throws vk::vulkan_error on Vulkan errors
    ShaderRegistry buildShaderRegistry(const vk::Vulkan& vk, bool fp16,
        const DllResourceArchive& archive, const std::filesystem::path& dll,
        ls::LsfgModel model = ls::LsfgModel::Lsfg31);

}
