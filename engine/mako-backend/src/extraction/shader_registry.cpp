/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "shader_registry.hpp"
#include "spirv_image_format.hpp"
#include "spirv_output_split.hpp"
#include "spirv_fp16.hpp"
#include "../shaders/color_conversion_spirv.hpp"
#include "model_resource_validation.hpp"
#include "lsfg_shader_set.hpp"
#include "mako-common/helpers/errors.hpp"
#include "mako-common/vulkan/shader.hpp"
#include "mako-common/vulkan/vulkan.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <vector>
#include <utility>

using namespace mako;
using namespace mako::backend;

namespace {
    bool splitOutputPipelinesSupported(const vk::Vulkan& vk) {
        VkPhysicalDeviceProperties properties{};
        vk.fi().GetPhysicalDeviceProperties(vk.physdev(), &properties);
        if (properties.vendorID != 0x1002 || properties.apiVersion < VK_API_VERSION_1_2)
            return false;
        VkPhysicalDeviceDriverProperties driver{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES,
        };
        VkPhysicalDeviceProperties2 extended{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
            .pNext = &driver,
        };
        vk.fi().GetPhysicalDeviceProperties2(vk.physdev(), &extended);
        // Register allocation and dead-code elimination are compiler-specific.
        // Other drivers keep the original path until separately qualified.
        return driver.driverID == VK_DRIVER_ID_MESA_RADV;
    }

    /// get the source code for a shader
    const std::vector<uint8_t>& getShaderSource(uint32_t id, bool perf,
            const DllResourceArchive& archive,
            const LsfgShaderSet& selection) {
        return selection.resource(archive, id, perf);
    }

    [[nodiscard]] const mako::backend::detail::LsfgShaderSpec& shaderSpec(
            const uint32_t id, const bool perf) {
        const auto specs = mako::backend::detail::lsfgShaderSpecs(perf);
        const auto found = std::ranges::find(
            specs, id, &mako::backend::detail::LsfgShaderSpec::logicalId
        );
        if (found == specs.end())
            throw ls::error("unknown LSFG shader contract: " + std::to_string(id));
        return *found;
    }

    [[nodiscard]] vk::Shader makeShader(
            const vk::Vulkan& vk, const uint32_t id, const bool perf,
            const DllResourceArchive& archive,
            const LsfgShaderSet& selection, const bool splitOutputs) {
        const auto& contract = shaderSpec(id, perf).contract;
        // These Quality convolutions have four independent outputs. Their
        // chain owners bind disjoint RGBA scratch banks, retaining the original
        // dependency before and after the dispatches. FP32 also gains from
        // splitting three lighter stages; at FP16 they measured no gain.
        const bool heavy = id == 270 || id == 260 || id == 261 || id == 264 || id == 265;
        const bool fp32Only = id == 259 || id == 263 || id == 269;
        if (splitOutputs && !perf && (heavy || (fp32Only && !selection.fp16))) {
            const auto& source = getShaderSource(id, perf, archive, selection);
            // At FP32 one pipeline per output still lowers register pressure
            // enough to win (about 10% per 2x batch on Navi 33); at FP16 the
            // repeated input reads cost more than the occupancy gains.
            if (heavy && !selection.fp16)
                if (auto parts = detail::splitConvertedImageWritesPerOutput(source))
                    return vk::Shader(vk, parts->at(0), contract.sampledImages,
                        contract.storageImages, contract.uniformBuffers, contract.samplers,
                        std::span<const std::vector<uint8_t>>(*parts).subspan(1));
            // Native shaders use the strict straight-line splitter; converted
            // ones need dead-code elimination to drop the other pair's work.
            if (auto split = selection.translated
                    ? detail::splitConvertedImageWrites(source)
                    : detail::splitIndependentImageWrites(source)) {
                return vk::Shader(vk, split->at(0), contract.sampledImages,
                    contract.storageImages, contract.uniformBuffers,
                    contract.samplers, split->at(1));
            }
        }
        return vk::Shader(
            vk, getShaderSource(id, perf, archive, selection),
            contract.sampledImages, contract.storageImages,
            contract.uniformBuffers, contract.samplers
        );
    }


    Lsfg31Shaders buildLsfg31Shaders(const vk::Vulkan& vk,
        const DllResourceArchive& archive, const LsfgShaderSet& selection);
}

ShaderRegistry backend::buildShaderRegistry(const vk::Vulkan& vk, bool fp16,
        const DllResourceArchive& archive, const std::filesystem::path& dll,
        const ls::LsfgModel model) {
    const auto selection = loadLsfgShaderSet(archive, dll, fp16, std::nullopt, model);
    if (selection.convertedFp16Stages)
        std::clog << "MAKO Renderer: LSFG fp16=converted; "
            << "converted_stages=" << selection.convertedFp16Stages << '\n';
    ShaderRegistry registry{
        .lsfg31Stages = std::nullopt,
        .lsfg40Stages = {},
        .hdr10_pq_to_scrgb = vk::Shader(
            vk, embedded::hdr10PqToScRgbSpirv, 1, 1, 0, 1
        ),
        .scrgb_to_hdr10_pq = vk::Shader(
            vk, embedded::scRgbToHdr10PqSpirv, 1, 1, 0, 1
        ),
        .scrgb_to_hdr10_pq_packed =
            vk.supportsStorageImageExtendedFormats()
                ? std::optional<vk::Shader>(std::in_place,
                    vk, embedded::scRgbToHdr10PqPackedSpirv, 1, 1, 0, 1)
                : std::nullopt,
        .is_fp16 = selection.fp16,
        .model = model,
    };
    if (model == ls::LsfgModel::Lsfg40) {
        // Every LSFG 4.0 stage writes format-less. Check the graph's own formats
        // at startup so an unsuitable GPU takes the MAKO FG fallback; a
        // context still checks its exchange formats when it opens.
        for (const auto format : {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R16G16_SFLOAT,
                VK_FORMAT_R16_SFLOAT, VK_FORMAT_R8_UNORM, VK_FORMAT_R16G16B16A16_SFLOAT})
            if (!vk.supportsStorageImageWriteWithoutFormat(format))
                throw ls::error("LSFG 4.0 needs format-less storage writes, which this GPU "
                    "lacks for format " + std::to_string(static_cast<int>(format)));
        registry.lsfg40Stages.reserve(detail::lsfg40ShaderSpecs().size());
        // As for LSFG 3.1 Quality on RADV, these four-output stages run as two
        // pipelines that each write one pair, lowering register pressure:
        // about 7% at FP16 and 37% at FP32 on Navi 33. At FP32 the heavy
        // convolutions gain another 8% with one pipeline per output; at FP16
        // that costs 5-7%. Splitting 411, 419 or 432 measured slower.
        const bool split = splitOutputPipelinesSupported(vk);
        const auto splitsWell = [](const uint32_t id) {
            return (id >= 406U && id <= 409U) || (id >= 412U && id <= 414U) ||
                id == 420U || id == 421U;
        };
        const auto perOutput = [fp16 = selection.fp16](const uint32_t id) {
            return !fp16 && id != 406U;
        };
        size_t splitStages = 0;
        for (const auto& spec : detail::lsfg40ShaderSpecs()) {
            const auto& source = selection.resource(archive, spec.resourceId, false);
            std::optional<std::array<std::vector<uint8_t>, 2>> halves;
            if (split && splitsWell(spec.resourceId) && perOutput(spec.resourceId))
                if (auto parts = detail::splitConvertedImageWritesPerOutput(source)) {
                    ++splitStages;
                    registry.lsfg40Stages.emplace_back(vk, parts->at(0),
                        spec.contract.sampledImages, spec.contract.storageImages,
                        spec.contract.uniformBuffers, spec.contract.samplers,
                        std::span<const std::vector<uint8_t>>(*parts).subspan(1));
                    continue;
                }
            if (split && splitsWell(spec.resourceId))
                halves = detail::splitConvertedImageWrites(source);
            splitStages += halves ? 1U : 0U;
            if (halves)
                registry.lsfg40Stages.emplace_back(vk, halves->at(0),
                    spec.contract.sampledImages, spec.contract.storageImages,
                    spec.contract.uniformBuffers, spec.contract.samplers, halves->at(1));
            else
                registry.lsfg40Stages.emplace_back(vk, source,
                    spec.contract.sampledImages, spec.contract.storageImages,
                    spec.contract.uniformBuffers, spec.contract.samplers);
        }
        if (splitStages)
            std::clog << "MAKO Renderer: LSFG split_output_stages=" << splitStages << '\n';
    } else {
        registry.lsfg31Stages.emplace(buildLsfg31Shaders(vk, archive, selection));
    }
    return registry;
}

namespace {
Lsfg31Shaders buildLsfg31Shaders(const vk::Vulkan& vk,
        const DllResourceArchive& archive, const LsfgShaderSet& selection) {
    const bool splitOutputs = splitOutputPipelinesSupported(vk);
    // patch the generate shader
    std::vector<uint8_t> generate_data = getShaderSource(256, false, archive, selection);
    std::vector<uint8_t> generate_data_hdr = generate_data;
    std::vector<uint8_t> generate_data_packed = generate_data;
    detail::patchStorageImageFormat(generate_data, 4); // Rgba8
    detail::patchStorageImageFormat(generate_data_hdr, 2); // Rgba16f
    detail::patchStorageImageFormat(generate_data_packed, 11); // Rgb10A2

    // load all other shaders
#define SHADER(id) makeShader(vk, id, PERF, archive, selection, splitOutputs)

    return {
#define PERF false
        .mipmaps = SHADER(255),
        .generate = vk::Shader(vk, generate_data,
            shaderSpec(256, PERF).contract.sampledImages,
            shaderSpec(256, PERF).contract.storageImages,
            shaderSpec(256, PERF).contract.uniformBuffers,
            shaderSpec(256, PERF).contract.samplers),
        .generate_hdr = vk::Shader(vk, generate_data_hdr,
            shaderSpec(256, PERF).contract.sampledImages,
            shaderSpec(256, PERF).contract.storageImages,
            shaderSpec(256, PERF).contract.uniformBuffers,
            shaderSpec(256, PERF).contract.samplers),
        .generate_pq_packed_source = std::move(generate_data_packed),
        .quality = {
            .alpha = {
                SHADER(267), SHADER(268), SHADER(269), SHADER(270)
            },
            .beta = {
                SHADER(275), SHADER(276), SHADER(277), SHADER(278),
                SHADER(279)
            },
            .gamma = {
                SHADER(257), SHADER(259), SHADER(260), SHADER(261),
                SHADER(262)
            },
            .delta = {
                SHADER(257), SHADER(263), SHADER(264), SHADER(265),
                SHADER(266), SHADER(258), SHADER(271), SHADER(272),
                SHADER(273), SHADER(274)
            }
        },
#undef PERF
#define PERF true
        .performance = {
            .alpha = {
                SHADER(267), SHADER(268), SHADER(269), SHADER(270)
            },
            .beta = {
                SHADER(275), SHADER(276), SHADER(277), SHADER(278),
                SHADER(279)
            },
            .gamma = {
                SHADER(257), SHADER(259), SHADER(260), SHADER(261),
                SHADER(262)
            },
            .delta = {
                SHADER(257), SHADER(263), SHADER(264), SHADER(265),
                SHADER(266), SHADER(258), SHADER(271), SHADER(272),
                SHADER(273), SHADER(274)
            }
        },
#undef PERF
    };

#undef SHADER
}
}

const Lsfg31Shaders& ShaderRegistry::lsfg31() const {
    if (!this->lsfg31Stages)
        throw ls::error("LSFG 3.1 stages are not loaded for this model");
    return *this->lsfg31Stages;
}

const vk::Shader& ShaderRegistry::lsfg40(const uint32_t resourceId) const {
    if (resourceId < 401U || resourceId - 401U >= this->lsfg40Stages.size())
        throw ls::error("LSFG 4.0 stage " + std::to_string(resourceId) + " is not loaded");
    return this->lsfg40Stages[resourceId - 401U];
}

vk::Shader Lsfg31Shaders::packedPqShader(const vk::Vulkan& vk) const {
    const auto& contract = shaderSpec(256, false).contract;
    return vk::Shader(vk, this->generate_pq_packed_source, contract.sampledImages,
        contract.storageImages, contract.uniformBuffers, contract.samplers);
}
