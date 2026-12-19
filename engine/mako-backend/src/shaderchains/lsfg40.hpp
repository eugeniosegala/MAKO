/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "../helpers/managed_shader.hpp"
#include "../helpers/utils.hpp"
#include "mako-common/vulkan/buffer.hpp"
#include "mako-common/vulkan/command_buffer.hpp"
#include "mako-common/vulkan/descriptor_pool.hpp"
#include "mako-common/vulkan/image.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include <vulkan/vulkan_core.h>

namespace mako::backend {

    /// LSFG 4.0's 32-byte constant buffer.
    struct Lsfg40Constants {
        std::array<int32_t, 2> inputOffset{};
        uint32_t advancedColorKind{};
        uint32_t hdrSupport{};
        float resolutionInvScale{};
        float timestamp{};
        std::array<uint32_t, 2> pad{};
    };
    static_assert(sizeof(Lsfg40Constants) == 32);

    /// LSFG 4.0's compute graph: per real frame, image preparation (401/402)
    /// and bidirectional coarse-to-fine motion with refinement (403, 405-432);
    /// per generated frame, one synthesis stage (404). Every stage reads only
    /// this graph's images or the model source, so the context keeps its
    /// prepass/output split, submission order and synchronization.
    class Lsfg40Graph {
    public:
        Lsfg40Graph(const Ctx& ctx,
            const std::pair<vk::Image, vk::Image>& sourceImages,
            const std::vector<vk::Image>& destImages,
            VkFormat sourceFormat, VkFormat destFormat);

        Lsfg40Graph(const Lsfg40Graph&) = delete;
        Lsfg40Graph& operator=(const Lsfg40Graph&) = delete;
        Lsfg40Graph(Lsfg40Graph&&) = delete;
        Lsfg40Graph& operator=(Lsfg40Graph&&) = delete;

        /// Zero every internal image and leave it in GENERAL. Temporal inputs
        /// read on the first frame must not be uninitialized memory.
        void initialize(const vk::Vulkan& vk, const vk::CommandBuffer& cmd) const;
        /// Image preparation and motion for real frame `fidx`.
        void recordPrepass(const vk::Vulkan& vk, const vk::CommandBuffer& cmd, size_t fidx) const;
        /// Synthesis of generated output `index` after real frame `fidx`.
        void recordOutput(const vk::Vulkan& vk, const vk::CommandBuffer& cmd,
            size_t index, size_t fidx) const;
        /// Upload a generated output's timestamp; its previous work is complete.
        void setTimestamp(const vk::Vulkan& vk, size_t index, float timestamp);

        [[nodiscard]] uint32_t levels() const { return this->levelCount; }
    private:
        struct Dispatch {
            ManagedShader shader;
            VkExtent2D groups;
            uint32_t batch{1}; //!< independent of the next batch-1 dispatches
        };

        uint32_t levelCount;
        uint32_t refinedLevels;
        uint32_t synthesisLevels;
        bool uiDetection;
        Lsfg40Constants defaults;

        // Declared before every descriptor that refers to them.
        std::optional<vk::DescriptorPool> pool;
        vk::Buffer prepassConstants;
        std::vector<vk::Buffer> outputConstants;

        std::vector<vk::Image> frameCopies; // [parity]
        std::vector<vk::Image> pyramid; // [level]
        std::vector<vk::Image> features; // [parity][level][4]
        std::vector<vk::Image> globalFeatures; // [parity][2]
        std::vector<std::vector<vk::Image>> scratch; // [level][6 or 8]
        std::vector<std::vector<vk::Image>> scratchB; // direction B, levels 1+
        std::vector<std::vector<vk::Image>> featureScratch; // [level][8] at level+2
        std::vector<vk::Image> motionA, motionB, refinedA, refinedB;
        std::vector<vk::Image> blendA0, blendA1, blendB0, blendB1;
        vk::Image tail0, tail1;
        vk::Image uiMask, uiHistory;
        vk::Image zero; //!< read for an unbound input: never written
        vk::Image sink; //!< written for an unbound output: never read
        vk::Image sinkB; //!< direction B's sink

        std::array<std::vector<Dispatch>, 2> prepass; // by source parity
        std::array<std::vector<Dispatch>, 2> outputs; // [parity][output]
    };

}
