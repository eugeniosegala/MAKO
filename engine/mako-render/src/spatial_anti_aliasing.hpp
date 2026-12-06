/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "mako-common/vulkan/buffer.hpp"
#include "mako-common/vulkan/descriptor_pool.hpp"
#include "mako-common/vulkan/descriptor_set.hpp"
#include "mako-common/vulkan/image.hpp"
#include "mako-common/vulkan/sampler.hpp"
#include "mako-common/vulkan/shader.hpp"
#include "mako-common/vulkan/vulkan.hpp"

#include <vulkan/vulkan_core.h>

namespace mako::layer {
    /// MAKO Scaler's optional anti-aliasing: SMAA 1x (HIGH preset, luma edges)
    /// over the game's source-resolution frame, before reconstruction. It
    /// reads the scaler's private input and writes an anti-aliased copy of the
    /// same size and format, which MAKO Scaler then samples instead.
    ///
    /// Arithmetic is always FP32. Edges and blending weights are RGBA8 images
    /// and the output keeps the input format, so the stage adds at most
    /// spatialAntiAliasingSourceBytesPerPixel to each source pixel.
    class SpatialAntiAliasing {
    public:
        /// @param input the scaler's private source image, sampled after the
        ///     per-frame source copy leaves it in TRANSFER_DST_OPTIMAL.
        /// @param inputFormat its format, which spatialAntiAliasingColor()
        ///     accepted for the frame's encoding.
        /// @param linearInput the source copy decoded an sRGB-format
        ///     swapchain to linear light (sourceCopyDecodesSrgb()), so edge
        ///     detection re-encodes it before taking luma.
        /// @throws ls::vulkan_error when a resource cannot be created.
        SpatialAntiAliasing(const vk::Vulkan& vk, VkExtent2D extent,
            const vk::Image& input, VkFormat inputFormat, bool linearInput);

        SpatialAntiAliasing(const SpatialAntiAliasing&) = delete;
        SpatialAntiAliasing& operator=(const SpatialAntiAliasing&) = delete;

        /// The anti-aliased frame. record() leaves it in GENERAL with its
        /// compute-shader writes still to be made visible by the caller.
        [[nodiscard]] const vk::Image& output() const { return this->blended; }

        /// Record edge detection, blending weights and neighbourhood
        /// blending. `uploadLookupTables` also records the 27 KB lookup-table
        /// upload first. The owner records it until a completed submission
        /// that carried it proves the tables resident (see
        /// SpatialScaler::lookupTablesUploaded()); later recordings on the
        /// same queue read them in GENERAL after that upload's barrier.
        void record(const vk::Vulkan& vk, VkCommandBuffer commandBuffer,
            bool uploadLookupTables) const;

    private:
        void recordLookupTableUpload(const vk::Vulkan& vk,
            VkCommandBuffer commandBuffer) const;

        VkExtent2D extent;
        const vk::Image& input;
        vk::Image edges;
        vk::Image weights;
        vk::Image blended;
        vk::Image areaTable;
        vk::Image searchTable;
        vk::Buffer areaStaging;
        vk::Buffer searchStaging;
        vk::Shader edgesShader;
        vk::Shader weightsShader;
        vk::Shader blendShader;
        vk::Sampler sampler;
        vk::DescriptorPool descriptorPool;
        vk::DescriptorSet edgesSet;
        vk::DescriptorSet weightsSet;
        vk::DescriptorSet blendSet;
    };

    /// Private bytes the stage adds per source pixel for an input format:
    /// RGBA8 edges and weights plus an output in the input's format.
    [[nodiscard]] constexpr VkDeviceSize spatialAntiAliasingSourceBytesPerPixel(
            const VkFormat inputFormat) noexcept {
        return 4 + 4 + (inputFormat == VK_FORMAT_R16G16B16A16_SFLOAT ? 8 : 4);
    }
}
