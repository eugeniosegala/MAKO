/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "../helpers/pointers.hpp"
#include "vulkan.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include <vulkan/vulkan_core.h>

namespace vk {
    /// vulkan shadermodule & pipeline wrapper
    class Shader {
    public:
        /// create a vulkan shader
        /// @param vk the vulkan instance
        /// @param code the SPIR-V bytecode
        /// @param sampledImages number of sampled images
        /// @param storageImages number of storage images
        /// @param buffers number of buffers
        /// @param samplers number of samplers
        /// @param independentCode optional second module with disjoint writes,
        /// identical layout, immutable shared inputs and no other side effects
        /// @throws ls::vulkan_error on failure
        Shader(const vk::Vulkan& vk, const std::vector<uint8_t>& code,
            size_t sampledImages, size_t storageImages,
            size_t buffers, size_t samplers,
            std::span<const uint8_t> independentCode = {});

        /// create a shader whose extra modules each write a disjoint subset of
        /// the stage's images, under the same layout and external dependencies
        Shader(const vk::Vulkan& vk, const std::vector<uint8_t>& code,
            size_t sampledImages, size_t storageImages,
            size_t buffers, size_t samplers,
            std::span<const std::vector<uint8_t>> independentCode);

        /// create a Vulkan shader directly from aligned SPIR-V words without
        /// constructing a process-startup byte vector
        Shader(const vk::Vulkan& vk, std::span<const uint32_t> code,
            size_t sampledImages, size_t storageImages,
            size_t buffers, size_t samplers, uint32_t pushConstantBytes = 0);

        /// get the descriptor set layout
        /// @returns the descriptor set layout
        [[nodiscard]] const auto& descriptorlayout() const { return *this->descriptorLayout; }

        /// get the pipeline layout
        /// @returns the pipeline layout
        [[nodiscard]] const auto& pipelinelayout() const { return *this->pipelineLayout; }
        /// get the pipeline
        /// @returns the pipeline
        [[nodiscard]] const auto& pipeline() const { return *this->pipeline_; }
        /// Optional second dispatch, covered by the same external dependencies.
        [[nodiscard]] VkPipeline independentPipeline() const {
            return this->independentPipelines_.empty() ? VK_NULL_HANDLE : *this->independentPipelines_.front();
        }
        /// Every extra dispatch, in order, covered by the same dependencies.
        [[nodiscard]] const auto& independentPipelines() const { return this->independentPipelines_; }
    private:
        ls::owned_ptr<VkShaderModule> shaderModule;
        ls::owned_ptr<VkDescriptorSetLayout> descriptorLayout;

        ls::owned_ptr<VkPipelineLayout> pipelineLayout;
        ls::owned_ptr<VkPipeline> pipeline_;
        std::vector<ls::owned_ptr<VkPipeline>> independentPipelines_;
    };
}
