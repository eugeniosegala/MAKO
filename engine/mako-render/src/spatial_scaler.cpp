/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "spatial_scaler.hpp"
#include "mako-common/vulkan/external_image.hpp"
#include "color_pipeline.hpp"
#include "cross12_geometry.hpp"

#include "mako-backend/dll_inspection.hpp"
#include "mako-backend/ls1.hpp"
#include "mako-common/helpers/errors.hpp"
#include "mako-common/helpers/pointers.hpp"
#include "mako-common/vulkan/buffer.hpp"
#include "mako-common/vulkan/descriptor_pool.hpp"
#include "mako-common/vulkan/descriptor_set.hpp"
#include "mako-common/vulkan/image.hpp"
#include "mako-common/vulkan/sampler.hpp"
#include "mako-common/vulkan/shader.hpp"
#include "shaders/cross12_smaa_luts.hpp"
#include "shaders/cross12_spirv.hpp"
#include "shaders/spatial_scaling_spirv.hpp"
#include "spatial_anti_aliasing.hpp"
#include "spatial_scaling_policy.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <vulkan/vulkan_core.h>

using namespace mako::layer;

namespace {
    std::span<const uint32_t> scalingShader(const VkFormat format, const bool fp16) {
        switch (format) {
            case VK_FORMAT_R8G8B8A8_UNORM:
                if (fp16)
                    return mako::layer::embedded::spatialScalingRgba8Fp16Spirv;
                return mako::layer::embedded::spatialScalingRgba8Spirv;
            case VK_FORMAT_R16G16B16A16_SFLOAT:
                if (fp16)
                    return mako::layer::embedded::spatialScalingRgba16fFp16Spirv;
                return mako::layer::embedded::spatialScalingRgba16fSpirv;
            default:
                throw ls::vulkan_error(
                    "unsupported spatial-scaling working format"
                );
        }
    }

    /// The direct variant writes through the view's own storage format.
    std::span<const uint32_t> directScalingShader(const bool fp16) {
        if (fp16)
            return mako::layer::embedded::spatialScalingDirectFp16Spirv;
        return mako::layer::embedded::spatialScalingDirectSpirv;
    }

    VkExtent2D doubledExtent(const VkExtent2D extent) {
        if (extent.width > UINT32_MAX / 2 || extent.height > UINT32_MAX / 2)
            throw ls::vulkan_error("LS1 feature extent overflows Vulkan limits");
        return {extent.width * 2, extent.height * 2};
    }

    VkImageMemoryBarrier imageBarrier(
            const VkImage image,
            const VkAccessFlags sourceAccess,
            const VkAccessFlags destinationAccess,
            const VkImageLayout oldLayout,
            const VkImageLayout newLayout) {
        return {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = sourceAccess,
            .dstAccessMask = destinationAccess,
            .oldLayout = oldLayout,
            .newLayout = newLayout,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = image,
            .subresourceRange = {
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .baseMipLevel = 0,
                .levelCount = 1,
                .baseArrayLayer = 0,
                .layerCount = 1,
            },
        };
    }

    VkImageBlit blitRegion(
            const VkExtent2D source, const VkExtent2D destination) {
        return {
            .srcSubresource = {
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .mipLevel = 0,
                .baseArrayLayer = 0,
                .layerCount = 1,
            },
            .srcOffsets = {
                {0, 0, 0},
                {
                    static_cast<int32_t>(source.width),
                    static_cast<int32_t>(source.height),
                    1,
                },
            },
            .dstSubresource = {
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .mipLevel = 0,
                .baseArrayLayer = 0,
                .layerCount = 1,
            },
            .dstOffsets = {
                {0, 0, 0},
                {
                    static_cast<int32_t>(destination.width),
                    static_cast<int32_t>(destination.height),
                    1,
                },
            },
        };
    }

    /// Copy the application's source rectangle into the private input image;
    /// every spatial graph starts with this step.
    void recordSourceCopy(const vk::Vulkan& vk, const VkCommandBuffer handle,
            const VkImage sourceImage, const VkImageLayout sourceLayout,
            const vk::Image& input, const VkExtent2D sourceSize) {
        const std::array inputBarriers{
            imageBarrier(
                sourceImage, VK_ACCESS_MEMORY_WRITE_BIT,
                VK_ACCESS_TRANSFER_READ_BIT, sourceLayout,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
            ),
            imageBarrier(
                input.handle(), VK_ACCESS_NONE,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
            ),
        };
        vk.df().CmdPipelineBarrier(
            handle, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr,
            static_cast<uint32_t>(inputBarriers.size()), inputBarriers.data()
        );
        const auto sourceCopy = blitRegion(sourceSize, sourceSize);
        vk.df().CmdBlitImage(
            handle, sourceImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            input.handle(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1, &sourceCopy, VK_FILTER_NEAREST
        );
    }

    /// A storage-only view of an application-owned swapchain image. The usage
    /// restriction keeps the view valid when the swapchain is mutable-format.
    ls::owned_ptr<VkImageView> createStorageView(const vk::Vulkan& vk,
            const VkImage image, const VkFormat format) {
        const VkImageViewUsageCreateInfo usage{
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO,
            .usage = VK_IMAGE_USAGE_STORAGE_BIT,
        };
        const VkImageViewCreateInfo viewInfo{
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .pNext = &usage,
            .image = image,
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = format,
            .subresourceRange = {
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .baseMipLevel = 0,
                .levelCount = 1,
                .baseArrayLayer = 0,
                .layerCount = 1,
            },
        };
        VkImageView handle{};
        const auto result = vk.df().CreateImageView(
            vk.dev(), &viewInfo, VK_NULL_HANDLE, &handle);
        if (result != VK_SUCCESS)
            throw ls::vulkan_error(result, "vkCreateImageView() failed for a spatial presentation target");
        return ls::owned_ptr<VkImageView>(
            new VkImageView(handle),
            [dev = vk.dev(), destroy = vk.df().DestroyImageView](VkImageView& view) {
                destroy(dev, view, VK_NULL_HANDLE);
            }
        );
    }

    /// Bind a final pass's inputs and one presentation target view, using the
    /// common layout: buffer 0, sampler 16, sampled images from 32, storage 48.
    /// Sets are released with their pool.
    VkDescriptorSet allocatePresentationSet(const vk::Vulkan& vk,
            const vk::DescriptorPool& pool, const vk::Shader& shader,
            const vk::Buffer* parameters, const vk::Sampler& sampler,
            const std::span<const VkImageView> sampled, const VkImageView target) {
        const VkDescriptorSetAllocateInfo allocation{
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = pool.handle(),
            .descriptorSetCount = 1,
            .pSetLayouts = &shader.descriptorlayout(),
        };
        VkDescriptorSet set{};
        const auto result = vk.df().AllocateDescriptorSets(vk.dev(), &allocation, &set);
        if (result != VK_SUCCESS)
            throw ls::vulkan_error(result, "vkAllocateDescriptorSets() failed for a spatial presentation target");
        std::vector<VkDescriptorImageInfo> imageInfos;
        imageInfos.reserve(sampled.size() + 2);
        std::vector<VkWriteDescriptorSet> writes;
        writes.reserve(sampled.size() + 3);
        VkDescriptorBufferInfo bufferInfo{};
        if (parameters) {
            bufferInfo = {.buffer = parameters->handle(), .range = parameters->length()};
            writes.push_back({
                .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                .dstSet = set, .dstBinding = 0, .descriptorCount = 1,
                .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                .pBufferInfo = &bufferInfo,
            });
        }
        writes.push_back({
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = set, .dstBinding = 16, .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
            .pImageInfo = &imageInfos.emplace_back(VkDescriptorImageInfo{
                .sampler = sampler.handle(),
            }),
        });
        for (size_t index = 0; index < sampled.size(); ++index) {
            writes.push_back({
                .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                .dstSet = set, .dstBinding = static_cast<uint32_t>(32 + index),
                .descriptorCount = 1,
                .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                .pImageInfo = &imageInfos.emplace_back(VkDescriptorImageInfo{
                    .imageView = sampled[index],
                    .imageLayout = VK_IMAGE_LAYOUT_GENERAL,
                }),
            });
        }
        writes.push_back({
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = set, .dstBinding = 48, .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
            .pImageInfo = &imageInfos.emplace_back(VkDescriptorImageInfo{
                .imageView = target,
                .imageLayout = VK_IMAGE_LAYOUT_GENERAL,
            }),
        });
        vk.df().UpdateDescriptorSets(vk.dev(),
            static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);
        return set;
    }


    void bindAndDispatch(const vk::Vulkan& vk,
            const VkCommandBuffer commandBuffer,
            const vk::Shader& shader,
            const VkDescriptorSet descriptor,
            const VkExtent2D extent) {
        vk.df().CmdBindPipeline(
            commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, shader.pipeline()
        );
        vk.df().CmdBindDescriptorSets(
            commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE,
            shader.pipelinelayout(), 0, 1, &descriptor, 0, nullptr
        );
        vk.df().CmdDispatch(
            commandBuffer, (extent.width + 15) / 16,
            (extent.height + 15) / 16, 1
        );
    }

    void bindAndDispatch(const vk::Vulkan& vk,
            const VkCommandBuffer commandBuffer,
            const vk::Shader& shader,
            const vk::DescriptorSet& descriptorSet,
            const VkExtent2D extent) {
        bindAndDispatch(vk, commandBuffer, shader, descriptorSet.handle(), extent);
    }

    constexpr VkExtent2D cross12AreaLutExtent{160, 560};
    constexpr VkExtent2D cross12SearchLutExtent{64, 16};
    static_assert(sizeof(mako::layer::embedded::cross12AreaLut) ==
        static_cast<size_t>(cross12AreaLutExtent.width) *
            cross12AreaLutExtent.height * 2,
        "Cross12 SMAA area LUT must be 160x560 RG8");
    static_assert(sizeof(mako::layer::embedded::cross12SearchLut) ==
        static_cast<size_t>(cross12SearchLutExtent.width) *
            cross12SearchLutExtent.height,
        "Cross12 SMAA search LUT must be 64x16 R8");

    /// Cross12's optional compact SMAA weights pass batches its per-tile edge
    /// list with subgroup ballot. Without both basic operations and ballot on
    /// the compute stage, the plain weights shader is the correct baseline.
    [[nodiscard]] bool cross12SubgroupBallotSupported(const vk::Vulkan& vk) {
        if (!vk.fi().GetPhysicalDeviceProperties2)
            return false;
        VkPhysicalDeviceSubgroupProperties subgroup{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES,
        };
        VkPhysicalDeviceProperties2 properties{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
            .pNext = &subgroup,
        };
        vk.fi().GetPhysicalDeviceProperties2(vk.physdev(), &properties);
        const VkSubgroupFeatureFlags required =
            VK_SUBGROUP_FEATURE_BASIC_BIT | VK_SUBGROUP_FEATURE_BALLOT_BIT;
        return (subgroup.supportedStages & VK_SHADER_STAGE_COMPUTE_BIT) != 0 &&
            (subgroup.supportedOperations & required) == required;
    }

    VkBufferImageCopy wholeImageCopy(const VkExtent2D extent) {
        return {
            .bufferOffset = 0,
            .bufferRowLength = 0,
            .bufferImageHeight = 0,
            .imageSubresource = {
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .mipLevel = 0,
                .baseArrayLayer = 0,
                .layerCount = 1,
            },
            .imageOffset = {0, 0, 0},
            .imageExtent = {extent.width, extent.height, 1},
        };
    }

    /// Submit on the presentation queue from the first frame, when the
    /// application already externally synchronizes that queue. Swapchain
    /// construction does not own the queue and cannot submit this upload.
    void uploadCross12SmaaLuts(const vk::Vulkan& vk,
            const vk::Image& areaLut, const vk::Image& searchLut) {
        if (vk.queue() == VK_NULL_HANDLE)
            throw ls::vulkan_error("Cross12 SMAA LUT upload needs a device queue");
        const vk::Buffer areaStaging(vk,
            mako::layer::embedded::cross12AreaLut.data(),
            sizeof(mako::layer::embedded::cross12AreaLut),
            VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        const vk::Buffer searchStaging(vk,
            mako::layer::embedded::cross12SearchLut.data(),
            sizeof(mako::layer::embedded::cross12SearchLut),
            VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        vk::CommandBuffer command(vk);
        command.begin(vk, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);
        const std::array transitions{
            imageBarrier(areaLut.handle(), VK_ACCESS_NONE,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL),
            imageBarrier(searchLut.handle(), VK_ACCESS_NONE,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL),
        };
        vk.df().CmdPipelineBarrier(command.handle(),
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            0, 0, nullptr, 0, nullptr,
            static_cast<uint32_t>(transitions.size()), transitions.data());
        const auto areaCopy = wholeImageCopy(cross12AreaLutExtent);
        vk.df().CmdCopyBufferToImage(command.handle(), areaStaging.handle(),
            areaLut.handle(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &areaCopy);
        const auto searchCopy = wholeImageCopy(cross12SearchLutExtent);
        vk.df().CmdCopyBufferToImage(command.handle(), searchStaging.handle(),
            searchLut.handle(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &searchCopy);
        const std::array acquisition{
            imageBarrier(areaLut.handle(), VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_GENERAL),
            imageBarrier(searchLut.handle(), VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_GENERAL),
        };
        vk.df().CmdPipelineBarrier(command.handle(),
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            0, 0, nullptr, 0, nullptr,
            static_cast<uint32_t>(acquisition.size()), acquisition.data());
        command.end(vk);
        command.submit(vk);
    }

    [[nodiscard]] vk::Limits cross12DescriptorLimits(const bool smaa) {
        if (!smaa) {
            return {
                .sets = 1,
                .uniform_buffers = 0U,
                .samplers = 1,
                .sampled_images = 1,
                .storage_images = 1,
            };
        }
        // Edge, weights, blend and scale; presentation targets use their own
        // descriptor pool.
        return {
            .sets = 4,
            .uniform_buffers = 0U,
            .samplers = 4,
            .sampled_images = 7,
            .storage_images = 4,
        };
    }

    [[nodiscard]] std::span<const uint32_t> cross12ScaleSpirv(
            const uint32_t period, const bool fp16) {
        switch (period) {
            case 2: return mako::layer::embedded::cross12Scale2Spirv;
            case 3:
                if (fp16)
                    return mako::layer::embedded::cross12Fp16Spirv;
                return mako::layer::embedded::cross12Spirv;
            case 4: return mako::layer::embedded::cross12Scale4Spirv;
            case 5: return mako::layer::embedded::cross12Scale5Spirv;
            case 6: return mako::layer::embedded::cross12Scale6Spirv;
            default:
                throw ls::vulkan_error("unsupported Cross12 scale ratio");
        }
    }

    class Pipeline {
    public:
        virtual ~Pipeline() = default;
        [[nodiscard]] virtual const vk::Image& input() const = 0;
        [[nodiscard]] virtual const vk::Image& output() const = 0;
        virtual void configureDirectOutputs(
            const vk::Vulkan&,
            std::span<const std::reference_wrapper<const vk::Image>>) = 0;
        virtual void clearDirectOutputs() = 0;
        [[nodiscard]] virtual size_t directOutputCount() const = 0;
        [[nodiscard]] virtual bool hasDirectOutput(VkImage) const = 0;
        virtual void recordCompute(
            const vk::Vulkan&, VkCommandBuffer,
            VkImage directOutput = VK_NULL_HANDLE
        ) const = 0;
        [[nodiscard]] virtual uint32_t modelVariant() const { return 0; }
        /// Whether reconstruction samples an anti-aliased source and, when a
        /// requested stage is not running, its reason code and detail.
        [[nodiscard]] virtual bool antiAliasingActive() const { return false; }
        [[nodiscard]] virtual std::string_view antiAliasingInactiveReason() const { return {}; }
        [[nodiscard]] virtual std::string_view antiAliasingFallback() const { return {}; }
        /// Whether recordings still carry the anti-aliasing lookup-table
        /// upload, and the signal that a submission carrying it completed.
        [[nodiscard]] virtual bool lookupTableUploadPending() const { return false; }
        virtual void lookupTablesUploaded() {}
        /// Bind application-owned presentation images that reconstruction
        /// writes directly. Pipelines without that path keep the copy-back.
        virtual bool configureDirectPresentationOutputs(const vk::Vulkan&,
                std::span<const VkImage>, VkFormat) {
            return false;
        }
        virtual void clearDirectPresentationOutputs() {}
        [[nodiscard]] virtual size_t directPresentationOutputCount() const { return 0; }
        [[nodiscard]] virtual bool hasDirectPresentationOutput(VkImage) const { return false; }
        /// Reconstruct straight into a bound presentation image after the
        /// source copy, transitioning it from the layout it holds,
        /// initialLayout, and leaving it in finalLayout.
        virtual void recordDirectPresentation(const vk::Vulkan&, VkCommandBuffer,
                VkImage, VkImageLayout, VkImageLayout) const {
            throw ls::vulkan_error("spatial pipeline has no direct presentation output");
        }
    };

    [[nodiscard]] std::optional<size_t> directOutputIndex(
            const std::span<const VkImage> outputs,
            const VkImage image) {
        for (size_t index = 0; index < outputs.size(); ++index) {
            if (outputs[index] == image)
                return index;
        }
        return std::nullopt;
    }

    /// Storage views and descriptor sets for the swapchain images one final
    /// pass writes directly. Sets are released with the pool.
    struct PresentationTargets {
        std::optional<vk::DescriptorPool> pool;
        std::vector<ls::owned_ptr<VkImageView>> views;
        std::vector<VkDescriptorSet> sets;
        std::vector<VkImage> images;

        void clear() {
            this->sets.clear();
            this->pool.reset();
            this->views.clear();
            this->images.clear();
        }
        [[nodiscard]] std::optional<size_t> index(const VkImage image) const {
            return directOutputIndex(this->images, image);
        }
        /// Replace the bindings only after every view and set exists.
        void configure(const vk::Vulkan& vk, const std::span<const VkImage> targets,
                const VkFormat format, const vk::Shader& shader,
                const vk::Buffer* parameters, const vk::Sampler& sampler,
                const std::span<const VkImageView> sampled) {
            const auto count = static_cast<uint32_t>(targets.size());
            std::optional<vk::DescriptorPool> replacementPool;
            replacementPool.emplace(vk, vk::Limits{
                .sets = count,
                .uniform_buffers = parameters ? count : 0U,
                .samplers = count,
                .sampled_images = count * static_cast<uint32_t>(sampled.size()),
                .storage_images = count,
            });
            std::vector<ls::owned_ptr<VkImageView>> replacementViews;
            std::vector<VkDescriptorSet> replacementSets;
            replacementViews.reserve(targets.size());
            replacementSets.reserve(targets.size());
            for (const auto image : targets) {
                replacementViews.push_back(createStorageView(vk, image, format));
                replacementSets.push_back(allocatePresentationSet(vk, *replacementPool,
                    shader, parameters, sampler, sampled, *replacementViews.back()));
            }
            this->clear();
            this->pool = std::move(replacementPool);
            this->views = std::move(replacementViews);
            this->sets = std::move(replacementSets);
            this->images.assign(targets.begin(), targets.end());
        }
    };

    class NativeResolutionPipeline final : public Pipeline {
    public:
        NativeResolutionPipeline(const vk::Vulkan& vk,
                const VkExtent2D sourceExtent,
                const VkExtent2D presentationExtent,
                const VkFormat workingFormat, const VkFormat inputFormat) :
            sourceSize(sourceExtent),
            presentationSize(presentationExtent),
            workingFormat(workingFormat),
            sourceImage(vk, sourceExtent, inputFormat,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                    VK_IMAGE_USAGE_TRANSFER_SRC_BIT),
            reconstructedImage(vk, presentationExtent, workingFormat,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                    VK_IMAGE_USAGE_TRANSFER_SRC_BIT) {}

        [[nodiscard]] const vk::Image& input() const override {
            return this->sourceImage;
        }
        [[nodiscard]] const vk::Image& output() const override {
            return this->reconstructedImage;
        }
        void configureDirectOutputs(const vk::Vulkan&,
                const std::span<const std::reference_wrapper<const vk::Image>>
                    outputs) override {
            std::vector<VkImage> handles;
            handles.reserve(outputs.size());
            for (const auto& output : outputs)
                handles.push_back(output.get().handle());
            this->directOutputs = std::move(handles);
        }
        void clearDirectOutputs() override {
            this->directOutputs.clear();
        }
        [[nodiscard]] size_t directOutputCount() const override {
            return this->directOutputs.size();
        }
        [[nodiscard]] bool hasDirectOutput(
                const VkImage image) const override {
            return directOutputIndex(this->directOutputs, image).has_value();
        }
        void recordCompute(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer,
                const VkImage directOutput) const override {
            const VkImage outputImage = directOutput == VK_NULL_HANDLE
                ? this->reconstructedImage.handle() : directOutput;
            const std::array barriers{
                imageBarrier(
                    this->sourceImage.handle(), VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_ACCESS_TRANSFER_READ_BIT,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                ),
                imageBarrier(
                    outputImage, VK_ACCESS_NONE,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
                ),
            };
            vk.df().CmdPipelineBarrier(
                commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                0, nullptr, 0, nullptr,
                static_cast<uint32_t>(barriers.size()), barriers.data()
            );
            const auto region = blitRegion(
                this->sourceSize, this->presentationSize
            );
            vk.df().CmdBlitImage(
                commandBuffer,
                this->sourceImage.handle(),
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                outputImage,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                1, &region, VK_FILTER_LINEAR
            );
            const auto outputBarrier = imageBarrier(
                outputImage,
                VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_ACCESS_TRANSFER_READ_BIT,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
            );
            vk.df().CmdPipelineBarrier(
                commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                0, nullptr, 0, nullptr, 1, &outputBarrier
            );
        }

        bool configureDirectPresentationOutputs(const vk::Vulkan&,
                const std::span<const VkImage> images,
                const VkFormat format) override {
            if (!directNativePresentationFormatCompatible(
                    this->workingFormat, format))
                return false;
            this->presentationTargets.assign(images.begin(), images.end());
            return true;
        }
        void clearDirectPresentationOutputs() override {
            this->presentationTargets.clear();
        }
        [[nodiscard]] size_t directPresentationOutputCount() const override {
            return this->presentationTargets.size();
        }
        [[nodiscard]] bool hasDirectPresentationOutput(
                const VkImage image) const override {
            return directOutputIndex(this->presentationTargets, image).has_value();
        }
        /// One linear blit from the copied source replaces the presentation-
        /// sized private output, its write and its copy-back. The target keeps
        /// the transitions the copy-back used.
        void recordDirectPresentation(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer,
                const VkImage target, const VkImageLayout initialLayout,
                const VkImageLayout finalLayout) const override {
            if (!this->hasDirectPresentationOutput(target))
                throw ls::vulkan_error("spatial presentation target is not bound");
            const std::array barriers{
                imageBarrier(
                    this->sourceImage.handle(), VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_ACCESS_TRANSFER_READ_BIT,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                ),
                imageBarrier(
                    target,
                    initialLayout == VK_IMAGE_LAYOUT_UNDEFINED
                        ? VK_ACCESS_NONE : VK_ACCESS_MEMORY_READ_BIT,
                    VK_ACCESS_TRANSFER_WRITE_BIT, initialLayout,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
                ),
            };
            vk.df().CmdPipelineBarrier(
                commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                0, nullptr, 0, nullptr,
                static_cast<uint32_t>(barriers.size()), barriers.data()
            );
            const auto region = blitRegion(
                this->sourceSize, this->presentationSize
            );
            vk.df().CmdBlitImage(
                commandBuffer,
                this->sourceImage.handle(),
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                1, &region, VK_FILTER_LINEAR
            );
            const auto finalBarrier = imageBarrier(
                target, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_ACCESS_MEMORY_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                finalLayout
            );
            vk.df().CmdPipelineBarrier(
                commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0,
                0, nullptr, 0, nullptr, 1, &finalBarrier
            );
        }

    private:
        VkExtent2D sourceSize{};
        VkExtent2D presentationSize{};
        VkFormat workingFormat{};
        vk::Image sourceImage;
        vk::Image reconstructedImage;
        std::vector<VkImage> directOutputs;
        std::vector<VkImage> presentationTargets;
    };

    class MakoPipeline final : public Pipeline {
    public:
        struct alignas(16) Parameters {
            float sourceWidth;
            float sourceHeight;
            float presentationWidth;
            float presentationHeight;
            float sharpness;
            float reserved0{0.0F};
            float reserved1{0.0F};
            float reserved2{0.0F};
        };

        MakoPipeline(const vk::Vulkan& vk,
                const VkExtent2D sourceExtent,
                const VkExtent2D presentationExtent,
                const VkFormat workingFormat,
                const float sharpness, const bool fp16, const VkFormat inputFormat,
                const bool antiAliasingRequested,
                const mako::backend::FrameEncoding encoding, const bool linearSource) :
            sourceSize(sourceExtent),
            presentationSize(presentationExtent),
            sourceImage(vk, sourceExtent, inputFormat,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT),
            reconstructedImage(vk, presentationExtent, workingFormat,
                VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT),
            antiAliasing(antiAliasingRequested
                ? createAntiAliasing(vk, sourceExtent, this->sourceImage,
                    inputFormat, encoding, linearSource, this->antiAliasingCode,
                    this->antiAliasingReason)
                : nullptr),
            shader(vk, scalingShader(workingFormat, fp16), 1, 1, 1, 1),
            descriptorPool(vk, {
                .sets = 1,
                .uniform_buffers = 1,
                .samplers = 1,
                .sampled_images = 1,
                .storage_images = 1,
            }),
            sampler(vk, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                VK_COMPARE_OP_NEVER, false),
            parameterBuffer(vk, Parameters{
                .sourceWidth = static_cast<float>(sourceExtent.width),
                .sourceHeight = static_cast<float>(sourceExtent.height),
                .presentationWidth =
                    static_cast<float>(presentationExtent.width),
                .presentationHeight =
                    static_cast<float>(presentationExtent.height),
                .sharpness = sharpness,
            }),
            descriptorSet(vk, this->descriptorPool, this->shader,
                std::vector<ls::R<const vk::Image>>{
                    std::cref(this->scalerInput())
                },
                std::vector<ls::R<const vk::Image>>{
                    std::cref(this->reconstructedImage)
                },
                std::vector<ls::R<const vk::Sampler>>{
                    std::cref(this->sampler)
                },
                std::vector<ls::R<const vk::Buffer>>{
                    std::cref(this->parameterBuffer)
                }),
            workingFormat(workingFormat),
            fp16(fp16) {}

        [[nodiscard]] const vk::Image& input() const override {
            return this->sourceImage;
        }
        [[nodiscard]] const vk::Image& output() const override {
            return this->reconstructedImage;
        }
        void configureDirectOutputs(const vk::Vulkan& vk,
                const std::span<const std::reference_wrapper<const vk::Image>>
                    outputs) override {
            std::optional<vk::DescriptorPool> replacementPool;
            std::vector<vk::DescriptorSet> replacementSets;
            std::vector<VkImage> replacementHandles;
            if (!outputs.empty()) {
                const auto count = static_cast<uint32_t>(outputs.size());
                replacementPool.emplace(vk, vk::Limits{
                    .sets = count,
                    .uniform_buffers = count,
                    .samplers = count,
                    .sampled_images = count,
                    .storage_images = count,
                });
                replacementSets.reserve(outputs.size());
                replacementHandles.reserve(outputs.size());
                for (const auto& output : outputs) {
                    replacementSets.emplace_back(
                        vk, *replacementPool, this->shader,
                        std::vector<ls::R<const vk::Image>>{
                            std::cref(this->scalerInput())
                        },
                        std::vector<ls::R<const vk::Image>>{
                            std::cref(output.get())
                        },
                        std::vector<ls::R<const vk::Sampler>>{
                            std::cref(this->sampler)
                        },
                        std::vector<ls::R<const vk::Buffer>>{
                            std::cref(this->parameterBuffer)
                        }
                    );
                    replacementHandles.push_back(output.get().handle());
                }
            }

            this->directDescriptorSets.clear();
            this->directDescriptorPool.reset();
            this->directDescriptorPool = std::move(replacementPool);
            this->directDescriptorSets = std::move(replacementSets);
            this->directOutputs = std::move(replacementHandles);
        }
        void clearDirectOutputs() override {
            this->directDescriptorSets.clear();
            this->directDescriptorPool.reset();
            this->directOutputs.clear();
        }
        [[nodiscard]] size_t directOutputCount() const override {
            return this->directOutputs.size();
        }
        [[nodiscard]] bool hasDirectOutput(
                const VkImage image) const override {
            return directOutputIndex(this->directOutputs, image).has_value();
        }
        void recordCompute(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer,
                const VkImage directOutput) const override {
            const auto directIndex = directOutput == VK_NULL_HANDLE
                ? std::optional<size_t>{}
                : directOutputIndex(this->directOutputs, directOutput);
            this->recordReconstruction(vk, commandBuffer, this->shader,
                directIndex ? this->directDescriptorSets.at(*directIndex).handle()
                    : this->descriptorSet.handle(),
                directIndex ? directOutput : this->reconstructedImage.handle(),
                VK_IMAGE_LAYOUT_UNDEFINED, VK_ACCESS_TRANSFER_READ_BIT,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT);
        }

        bool configureDirectPresentationOutputs(const vk::Vulkan& vk,
                const std::span<const VkImage> images,
                const VkFormat format) override {
            if (!directSpatialPresentationFormatCompatible(
                    this->workingFormat, format, this->fp16))
                return false;
            if (images.empty()) {
                this->presentation.clear();
                return true;
            }
            if (!this->presentationShader)
                this->presentationShader.emplace(
                    vk, directScalingShader(this->fp16), 1, 1, 1, 1);
            const std::array sampled{this->scalerInput().imageview()};
            this->presentation.configure(vk, images, format,
                *this->presentationShader, &this->parameterBuffer,
                this->sampler, sampled);
            return true;
        }
        void clearDirectPresentationOutputs() override {
            this->presentation.clear();
        }
        [[nodiscard]] size_t directPresentationOutputCount() const override {
            return this->presentation.images.size();
        }
        [[nodiscard]] bool hasDirectPresentationOutput(
                const VkImage image) const override {
            return this->presentation.index(image).has_value();
        }
        void recordDirectPresentation(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer,
                const VkImage target, const VkImageLayout initialLayout,
                const VkImageLayout finalLayout) const override {
            const auto index = this->presentation.index(target);
            if (!index)
                throw ls::vulkan_error("spatial presentation target is not bound");
            this->recordReconstruction(vk, commandBuffer,
                *this->presentationShader, this->presentation.sets.at(*index),
                target, initialLayout, VK_ACCESS_MEMORY_READ_BIT, finalLayout,
                VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
        }

        [[nodiscard]] bool antiAliasingActive() const override {
            return this->antiAliasing != nullptr;
        }
        [[nodiscard]] std::string_view antiAliasingInactiveReason() const override {
            return this->antiAliasingCode;
        }
        [[nodiscard]] std::string_view antiAliasingFallback() const override {
            return this->antiAliasingReason;
        }
        [[nodiscard]] bool lookupTableUploadPending() const override {
            return this->antiAliasing && !this->lookupTablesResident;
        }
        void lookupTablesUploaded() override {
            this->lookupTablesResident = this->antiAliasing != nullptr;
        }

    private:
        /// Anti-aliasing is optional: an unsupported frame or a failed stage
        /// keeps MAKO Scaler on the unprocessed source and records why.
        static std::unique_ptr<SpatialAntiAliasing> createAntiAliasing(
                const vk::Vulkan& vk, const VkExtent2D extent,
                const vk::Image& input, const VkFormat inputFormat,
                const mako::backend::FrameEncoding encoding, const bool linearSource,
                std::string_view& code, std::string& reason) {
            switch (spatialAntiAliasingColor(encoding, inputFormat)) {
                case SpatialAntiAliasingColor::HdrOutput:
                    code = "hdr-output";
                    reason = "anti-aliasing supports SDR frames; HDR output runs MAKO Scaler without it";
                    return nullptr;
                case SpatialAntiAliasingColor::InputFormat:
                    code = "input-format";
                    reason = "anti-aliasing does not support this scaler input format";
                    return nullptr;
                case SpatialAntiAliasingColor::Supported:
                    break;
            }
            try {
                return std::make_unique<SpatialAntiAliasing>(
                    vk, extent, input, inputFormat, linearSource);
            } catch (const std::exception& error) {
                code = "setup-failed";
                reason = std::string("anti-aliasing setup failed: ") + error.what();
                return nullptr;
            }
        }

        /// The image reconstruction samples: the anti-aliased source when
        /// that stage runs, otherwise the copied source itself.
        [[nodiscard]] const vk::Image& scalerInput() const {
            return this->antiAliasing ? this->antiAliasing->output() : this->sourceImage;
        }

        /// Reconstruct from the copied source into `output`, then hand it to
        /// the next stage. The source copy's reads of `output` (an application
        /// image) finish first; reconstruction replaces every pixel. With
        /// anti-aliasing, its passes consume the copied source and their
        /// output becomes the sampled input.
        void recordReconstruction(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer, const vk::Shader& pass,
                const VkDescriptorSet descriptor, const VkImage output,
                const VkImageLayout initialLayout, const VkAccessFlags finalAccess,
                const VkImageLayout finalLayout,
                const VkPipelineStageFlags finalStage) const {
            if (this->antiAliasing)
                this->antiAliasing->record(vk, commandBuffer, !this->lookupTablesResident);
            const std::array barriers{
                this->antiAliasing
                    ? imageBarrier(
                        this->antiAliasing->output().handle(),
                        VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                        VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL
                    )
                    : imageBarrier(
                        this->sourceImage.handle(), VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_ACCESS_SHADER_READ_BIT,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_IMAGE_LAYOUT_GENERAL
                    ),
                imageBarrier(
                    output, VK_ACCESS_NONE,
                    VK_ACCESS_SHADER_WRITE_BIT, initialLayout,
                    VK_IMAGE_LAYOUT_GENERAL
                ),
            };
            vk.df().CmdPipelineBarrier(
                commandBuffer, this->antiAliasing
                    ? VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
                    : VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                0, nullptr, 0, nullptr,
                static_cast<uint32_t>(barriers.size()), barriers.data()
            );
            vk.df().CmdBindPipeline(
                commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, pass.pipeline()
            );
            vk.df().CmdBindDescriptorSets(
                commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                pass.pipelinelayout(), 0, 1, &descriptor, 0, nullptr
            );
            vk.df().CmdDispatch(
                commandBuffer,
                (this->presentationSize.width + 7) / 8,
                (this->presentationSize.height + 7) / 8, 1
            );
            const auto outputBarrier = imageBarrier(
                output, VK_ACCESS_SHADER_WRITE_BIT, finalAccess,
                VK_IMAGE_LAYOUT_GENERAL, finalLayout
            );
            vk.df().CmdPipelineBarrier(
                commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                finalStage, 0, 0, nullptr, 0, nullptr, 1, &outputBarrier
            );
        }

        VkExtent2D sourceSize{};
        VkExtent2D presentationSize{};
        vk::Image sourceImage;
        vk::Image reconstructedImage;
        // Initialized before the descriptor sets that sample scalerInput().
        std::string_view antiAliasingCode;
        std::string antiAliasingReason;
        std::unique_ptr<SpatialAntiAliasing> antiAliasing;
        // A completed submission carried the lookup-table upload.
        bool lookupTablesResident{false};
        vk::Shader shader;
        vk::DescriptorPool descriptorPool;
        vk::Sampler sampler;
        vk::Buffer parameterBuffer;
        vk::DescriptorSet descriptorSet;
        std::optional<vk::DescriptorPool> directDescriptorPool;
        std::vector<vk::DescriptorSet> directDescriptorSets;
        std::vector<VkImage> directOutputs;
        VkFormat workingFormat;
        bool fp16;
        std::optional<vk::Shader> presentationShader;
        PresentationTargets presentation;
    };

    /// Cross12 reconstructs exact p/(p-1) SDR RGBA8 pairs (2x, 3:2, 4:3, 5:4,
    /// 6:5). The 3:2 path keeps the measured folded 24x8 phase-paired kernel;
    /// 2x uses a direct-fetch 4x2 block per lane with compile-time table
    /// literals and folded outer rows; 4:3, 5:4 and 6:5 use vertical-first
    /// rolling four-column cell kernels with full outer rows. The optional SMAA variant runs
    /// upstream SMAA 1x edge, weights and blend passes at the source extent
    /// before the scale. A fused blend was measured 30-50% slower on Rembrandt
    /// because every scale tap re-evaluates the neighborhood blend. FP16
    /// colour arithmetic is optional; phase coordinates stay FP32 and storage
    /// stays RGBA8. Direct presentation reuses the scale shader into
    /// R8G8B8A8_UNORM swapchain images when storage writes are proven; other
    /// formats keep the private-output copy path.
    class Cross12Pipeline final : public Pipeline {
    public:
        Cross12Pipeline(const vk::Vulkan& vk,
                const VkExtent2D sourceExtent,
                const VkExtent2D presentationExtent,
                const bool smaa, const bool fp16,
                const uint32_t period, const float sharpness) :
            sourceSize(sourceExtent),
            presentationSize(presentationExtent),
            period(period),
            sharpness(std::clamp(sharpness, 0.0F, 1.0F)),
            sourceImage(vk, sourceExtent, VK_FORMAT_R8G8B8A8_UNORM,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT),
            reconstructedImage(vk, presentationExtent,
                VK_FORMAT_R8G8B8A8_UNORM,
                VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT),
            scaleShader(vk, cross12ScaleSpirv(period, fp16), 1, 1, 0, 1,
                sizeof(float)),
            sampler(vk, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                VK_COMPARE_OP_NEVER, false),
            descriptorPool(vk, cross12DescriptorLimits(smaa)),
            smaa(smaa),
            fp16(fp16) {
            if (!this->smaa) {
                this->scaleSet.emplace(vk, this->descriptorPool,
                    this->scaleShader,
                    std::vector<ls::R<const vk::Image>>{
                        std::cref(this->sourceImage)
                    },
                    std::vector<ls::R<const vk::Image>>{
                        std::cref(this->reconstructedImage)
                    },
                    std::vector<ls::R<const vk::Sampler>>{
                        std::cref(this->sampler)
                    },
                    std::vector<ls::R<const vk::Buffer>>{});
                return;
            }
            this->edgeImage.emplace(vk, sourceExtent,
                VK_FORMAT_R8G8B8A8_UNORM,
                VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
            this->weightsImage.emplace(vk, sourceExtent,
                VK_FORMAT_R8G8B8A8_UNORM,
                VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
            this->blendedImage.emplace(vk, sourceExtent,
                VK_FORMAT_R8G8B8A8_UNORM,
                VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
            this->areaLut.emplace(vk, cross12AreaLutExtent,
                VK_FORMAT_R8G8_UNORM,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
            this->searchLut.emplace(vk, cross12SearchLutExtent,
                VK_FORMAT_R8_UNORM,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
            this->edgeShader.emplace(vk,
                std::span<const uint32_t>{
                    mako::layer::embedded::cross12EdgeSpirv
                }, 1, 1, 0, 1);
            const std::span<const uint32_t> weights =
                cross12SubgroupBallotSupported(vk)
                    ? std::span<const uint32_t>{
                        mako::layer::embedded::cross12CompactWeightsSpirv
                    }
                    : std::span<const uint32_t>{
                        mako::layer::embedded::cross12WeightsSpirv
                    };
            this->weightsShader.emplace(vk, weights, 3, 1, 0, 1);
            this->blendShader.emplace(vk,
                std::span<const uint32_t>{
                    mako::layer::embedded::cross12BlendSpirv
                }, 2, 1, 0, 1);
            this->edgeSet.emplace(vk, this->descriptorPool,
                *this->edgeShader,
                std::vector<ls::R<const vk::Image>>{
                    std::cref(this->sourceImage)
                },
                std::vector<ls::R<const vk::Image>>{
                    std::cref(*this->edgeImage)
                },
                std::vector<ls::R<const vk::Sampler>>{
                    std::cref(this->sampler)
                },
                std::vector<ls::R<const vk::Buffer>>{});
            this->weightsSet.emplace(vk, this->descriptorPool,
                *this->weightsShader,
                std::vector<ls::R<const vk::Image>>{
                    std::cref(*this->edgeImage),
                    std::cref(*this->areaLut),
                    std::cref(*this->searchLut)
                },
                std::vector<ls::R<const vk::Image>>{
                    std::cref(*this->weightsImage)
                },
                std::vector<ls::R<const vk::Sampler>>{
                    std::cref(this->sampler)
                },
                std::vector<ls::R<const vk::Buffer>>{});
            this->blendSet.emplace(vk, this->descriptorPool,
                *this->blendShader,
                std::vector<ls::R<const vk::Image>>{
                    std::cref(this->sourceImage),
                    std::cref(*this->weightsImage)
                },
                std::vector<ls::R<const vk::Image>>{
                    std::cref(*this->blendedImage)
                },
                std::vector<ls::R<const vk::Sampler>>{
                    std::cref(this->sampler)
                },
                std::vector<ls::R<const vk::Buffer>>{});
            this->scaleSet.emplace(vk, this->descriptorPool,
                this->scaleShader,
                std::vector<ls::R<const vk::Image>>{
                    std::cref(*this->blendedImage)
                },
                std::vector<ls::R<const vk::Image>>{
                    std::cref(this->reconstructedImage)
                },
                std::vector<ls::R<const vk::Sampler>>{
                    std::cref(this->sampler)
                },
                std::vector<ls::R<const vk::Buffer>>{});
        }

        [[nodiscard]] const vk::Image& input() const override {
            return this->sourceImage;
        }
        [[nodiscard]] const vk::Image& output() const override {
            return this->reconstructedImage;
        }
        void configureDirectOutputs(const vk::Vulkan&,
                std::span<const std::reference_wrapper<const vk::Image>>)
            override {}
        void clearDirectOutputs() override {}
        [[nodiscard]] size_t directOutputCount() const override { return 0; }
        [[nodiscard]] bool hasDirectOutput(const VkImage) const override {
            return false;
        }
        void recordCompute(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer,
                const VkImage) const override {
            if (this->smaa) {
                if (!this->lutsUploaded) {
                    uploadCross12SmaaLuts(vk, *this->areaLut, *this->searchLut);
                    this->lutsUploaded = true;
                }
                this->recordSmaa(vk, commandBuffer);
            } else {
                this->recordScale(vk, commandBuffer);
            }
        }

        bool configureDirectPresentationOutputs(const vk::Vulkan& vk,
                const std::span<const VkImage> images,
                const VkFormat format) override {
            // Cross12's rgba8 storage layout matches R8G8B8A8_UNORM only.
            if (format != VK_FORMAT_R8G8B8A8_UNORM)
                return false;
            if (images.empty()) {
                this->presentation.clear();
                return true;
            }
            const std::array sampled{
                this->smaa ? this->blendedImage->imageview()
                           : this->sourceImage.imageview()
            };
            this->presentation.configure(vk, images, format, this->scaleShader,
                nullptr, this->sampler, sampled);
            return true;
        }
        void clearDirectPresentationOutputs() override {
            this->presentation.clear();
        }
        [[nodiscard]] size_t directPresentationOutputCount() const override {
            return this->presentation.images.size();
        }
        [[nodiscard]] bool hasDirectPresentationOutput(
                const VkImage image) const override {
            return this->presentation.index(image).has_value();
        }
        void recordDirectPresentation(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer,
                const VkImage target, const VkImageLayout initialLayout,
                const VkImageLayout finalLayout) const override {
            const auto index = this->presentation.index(target);
            if (!index)
                throw ls::vulkan_error("spatial presentation target is not bound");
            if (this->smaa) {
                if (!this->lutsUploaded) {
                    uploadCross12SmaaLuts(vk, *this->areaLut, *this->searchLut);
                    this->lutsUploaded = true;
                }
                this->recordSmaaPasses(vk, commandBuffer);
                this->recordScaleTo(vk, commandBuffer, target,
                    this->presentation.sets.at(*index),
                    this->blendedImage->handle(),
                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_LAYOUT_GENERAL,
                    initialLayout, finalLayout, VK_ACCESS_MEMORY_READ_BIT,
                    VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
                return;
            }
            this->recordScaleTo(vk, commandBuffer, target,
                this->presentation.sets.at(*index), this->sourceImage.handle(),
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, initialLayout, finalLayout,
                VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
        }

    private:
        static void bindPass(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer,
                const vk::Shader& shader, VkDescriptorSet handle) {
            vk.df().CmdBindPipeline(commandBuffer,
                VK_PIPELINE_BIND_POINT_COMPUTE, shader.pipeline());
            vk.df().CmdBindDescriptorSets(commandBuffer,
                VK_PIPELINE_BIND_POINT_COMPUTE, shader.pipelinelayout(),
                0, 1, &handle, 0, nullptr);
        }

        static void dispatchSmaa(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer,
                const vk::Shader& shader, const vk::DescriptorSet& set,
                const VkExtent2D extent) {
            bindPass(vk, commandBuffer, shader, set.handle());
            vk.df().CmdDispatch(commandBuffer,
                (extent.width + 15) / 16, (extent.height + 15) / 16, 1);
        }

        void dispatchScale(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer,
                const vk::Shader& shader, const VkDescriptorSet set,
                const VkExtent2D extent) const {
            bindPass(vk, commandBuffer, shader, set);
            const float sharpness = this->sharpness;
            vk.df().CmdPushConstants(commandBuffer, shader.pipelinelayout(),
                VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(sharpness), &sharpness);
            if (this->period == 2) {
                // 4x2 output block per lane: 32 columns by 16 rows per WG.
                vk.df().CmdDispatch(commandBuffer,
                    (extent.width + 32U) / 32U,
                    (extent.height + 16U) / 16U, 1);
                return;
            }
            if (this->period == 3) {
                // Eight triplets by eight rows per 24x8 workgroup.
                vk.df().CmdDispatch(commandBuffer,
                    (extent.width + 24U) / 24U,
                    (extent.height + 7U) / 8U, 1);
                return;
            }
            // Eight horizontal cells by eight rows per workgroup.
            const uint32_t tileWidth = 8U * this->period;
            vk.df().CmdDispatch(commandBuffer,
                (extent.width + tileWidth) / tileWidth,
                (extent.height + 7U) / 8U, 1);
        }

        void recordOutputBarrier(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer,
                const VkImage output,
                const VkAccessFlags finalAccess,
                const VkImageLayout finalLayout,
                const VkPipelineStageFlags finalStage) const {
            const auto barrier = imageBarrier(
                output, VK_ACCESS_SHADER_WRITE_BIT, finalAccess,
                VK_IMAGE_LAYOUT_GENERAL, finalLayout);
            vk.df().CmdPipelineBarrier(commandBuffer,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, finalStage, 0,
                0, nullptr, 0, nullptr, 1, &barrier);
        }

        void recordScaleTo(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer, const VkImage output,
                const VkDescriptorSet set, const VkImage sampled,
                const VkPipelineStageFlags sampledStage,
                const VkAccessFlags sampledAccess,
                const VkImageLayout sampledLayout,
                const VkImageLayout outputInitialLayout,
                const VkImageLayout outputFinalLayout,
                const VkAccessFlags outputFinalAccess =
                    VK_ACCESS_TRANSFER_READ_BIT,
                const VkPipelineStageFlags outputFinalStage =
                    VK_PIPELINE_STAGE_TRANSFER_BIT) const {
            const std::array pre{
                imageBarrier(sampled, sampledAccess, VK_ACCESS_SHADER_READ_BIT,
                    sampledLayout, VK_IMAGE_LAYOUT_GENERAL),
                imageBarrier(output, VK_ACCESS_NONE, VK_ACCESS_SHADER_WRITE_BIT,
                    outputInitialLayout, VK_IMAGE_LAYOUT_GENERAL),
            };
            vk.df().CmdPipelineBarrier(commandBuffer, sampledStage,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                0, nullptr, 0, nullptr,
                static_cast<uint32_t>(pre.size()), pre.data());
            dispatchScale(vk, commandBuffer, this->scaleShader, set,
                this->presentationSize);
            this->recordOutputBarrier(vk, commandBuffer, output,
                outputFinalAccess, outputFinalLayout, outputFinalStage);
        }

        void recordScale(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer) const {
            this->recordScaleTo(vk, commandBuffer,
                this->reconstructedImage.handle(), (*this->scaleSet).handle(),
                this->sourceImage.handle(), VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        }

        void recordSmaaPasses(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer) const {
            const std::array edgePre{
                imageBarrier(this->sourceImage.handle(),
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_IMAGE_LAYOUT_GENERAL),
                imageBarrier(this->edgeImage->handle(),
                    VK_ACCESS_NONE, VK_ACCESS_SHADER_WRITE_BIT,
                    VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL),
            };
            vk.df().CmdPipelineBarrier(commandBuffer,
                VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                0, nullptr, 0, nullptr,
                static_cast<uint32_t>(edgePre.size()), edgePre.data());
            dispatchSmaa(vk, commandBuffer, *this->edgeShader,
                *this->edgeSet, this->sourceSize);

            const std::array weightsPre{
                imageBarrier(this->edgeImage->handle(),
                    VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                    VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL),
                imageBarrier(this->weightsImage->handle(),
                    VK_ACCESS_NONE, VK_ACCESS_SHADER_WRITE_BIT,
                    VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL),
            };
            vk.df().CmdPipelineBarrier(commandBuffer,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                0, nullptr, 0, nullptr,
                static_cast<uint32_t>(weightsPre.size()), weightsPre.data());
            dispatchSmaa(vk, commandBuffer, *this->weightsShader,
                *this->weightsSet, this->sourceSize);

            const std::array blendPre{
                imageBarrier(this->weightsImage->handle(),
                    VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                    VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL),
                imageBarrier(this->blendedImage->handle(),
                    VK_ACCESS_NONE, VK_ACCESS_SHADER_WRITE_BIT,
                    VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL),
            };
            vk.df().CmdPipelineBarrier(commandBuffer,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                0, nullptr, 0, nullptr,
                static_cast<uint32_t>(blendPre.size()), blendPre.data());
            dispatchSmaa(vk, commandBuffer, *this->blendShader,
                *this->blendSet, this->sourceSize);
        }

        void recordSmaa(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer) const {
            this->recordSmaaPasses(vk, commandBuffer);
            this->recordScaleTo(vk, commandBuffer,
                this->reconstructedImage.handle(), (*this->scaleSet).handle(),
                this->blendedImage->handle(),
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_LAYOUT_GENERAL,
                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        }

        VkExtent2D sourceSize{};
        VkExtent2D presentationSize{};
        uint32_t period{3};
        float sharpness{0.0F};
        vk::Image sourceImage;
        vk::Image reconstructedImage;
        std::optional<vk::Image> edgeImage;
        std::optional<vk::Image> weightsImage;
        std::optional<vk::Image> blendedImage;
        std::optional<vk::Image> areaLut;
        std::optional<vk::Image> searchLut;
        vk::Shader scaleShader;
        std::optional<vk::Shader> edgeShader;
        std::optional<vk::Shader> weightsShader;
        std::optional<vk::Shader> blendShader;
        vk::Sampler sampler;
        vk::DescriptorPool descriptorPool;
        std::optional<vk::DescriptorSet> scaleSet;
        std::optional<vk::DescriptorSet> edgeSet;
        std::optional<vk::DescriptorSet> weightsSet;
        std::optional<vk::DescriptorSet> blendSet;
        PresentationTargets presentation;
        bool smaa;
        bool fp16;
        mutable bool lutsUploaded{false};
    };

    class Ls1Pipeline final : public Pipeline {
    public:
        struct alignas(16) Parameters {
            uint32_t sourceWidth;
            uint32_t sourceHeight;
            uint32_t capturedWidth;
            uint32_t capturedHeight;
            uint32_t sourceOffsetX{0};
            uint32_t sourceOffsetY{0};
            uint32_t gammaPreprocess{0};
            uint32_t reserved{0};
            uint32_t outputWidth;
            uint32_t outputHeight;
            uint32_t outputOffsetX{0};
            uint32_t outputOffsetY{0};
        };
        static_assert(sizeof(Parameters) == 48);

        Ls1Pipeline(const vk::Vulkan& vk,
                const VkExtent2D sourceExtent,
                const VkExtent2D presentationExtent,
                const mako::backend::Ls1ShaderSet& payloads,
                const VkFormat workingFormat, const bool shaderBoundary = false,
                const VkFormat inputFormat = VK_FORMAT_UNDEFINED) :
            sourceSize(sourceExtent),
            presentationSize(presentationExtent),
            performance(payloads.mode == mako::backend::Ls1Mode::Performance),
            variant(payloads.modelVariant),
            sourceImage(vk, sourceExtent,
                inputFormat == VK_FORMAT_UNDEFINED ? workingFormat : inputFormat,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                    (shaderBoundary ? VK_IMAGE_USAGE_STORAGE_BIT : 0U)),
            featureImage(vk, doubledExtent(sourceExtent), VK_FORMAT_R8_SNORM,
                VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT),
            reconstructedImage(vk, presentationExtent, workingFormat,
                VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                    (shaderBoundary ? VK_IMAGE_USAGE_SAMPLED_BIT : 0U)),
            stage1(vk, payloads.stage1, 1, 1, 1, 0),
            reconstruction(vk, payloads.reconstruction, 2, 1, 1, 1),
            descriptorPool(vk, {
                .sets = this->performance ? 2U : 4U,
                .uniform_buffers = this->performance ? 2U : 3U,
                .samplers = 1,
                .sampled_images = this->performance ? 3U : 5U,
                .storage_images = this->performance ? 2U : 4U,
            }),
            sampler(vk, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                VK_COMPARE_OP_NEVER, false),
            parameterBuffer(vk, Parameters{
                .sourceWidth = sourceExtent.width,
                .sourceHeight = sourceExtent.height,
                .capturedWidth = sourceExtent.width,
                .capturedHeight = sourceExtent.height,
                .outputWidth = presentationExtent.width,
                .outputHeight = presentationExtent.height,
            }),
            workingFormat(workingFormat),
            reconstructionDirectCode(payloads.reconstructionDirect) {
            if (!this->performance) {
                this->intermediateA.emplace(
                    vk, sourceExtent, VK_FORMAT_R8G8B8A8_UNORM,
                    VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
                );
                this->intermediateB.emplace(
                    vk, sourceExtent, VK_FORMAT_R8G8B8A8_UNORM,
                    VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
                );
                this->stage2.emplace(vk, payloads.stage2, 1, 1, 0, 0);
                this->stage3.emplace(vk, payloads.stage3, 1, 1, 1, 0);
            }

            const auto& firstOutput = this->performance
                ? this->featureImage : *this->intermediateA;
            this->stage1Descriptors.emplace(
                vk, this->descriptorPool, this->stage1,
                std::vector<ls::R<const vk::Image>>{
                    std::cref(this->sourceImage)
                },
                std::vector<ls::R<const vk::Image>>{
                    std::cref(firstOutput)
                }, std::vector<ls::R<const vk::Sampler>>{},
                std::vector<ls::R<const vk::Buffer>>{
                    std::cref(this->parameterBuffer)
                }
            );
            if (!this->performance) {
                this->stage2Descriptors.emplace(
                    vk, this->descriptorPool, *this->stage2,
                    std::vector<ls::R<const vk::Image>>{
                        std::cref(*this->intermediateA)
                    },
                    std::vector<ls::R<const vk::Image>>{
                        std::cref(*this->intermediateB)
                    },
                    std::vector<ls::R<const vk::Sampler>>{},
                    std::vector<ls::R<const vk::Buffer>>{}
                );
                this->stage3Descriptors.emplace(
                    vk, this->descriptorPool, *this->stage3,
                    std::vector<ls::R<const vk::Image>>{
                        std::cref(*this->intermediateB)
                    },
                    std::vector<ls::R<const vk::Image>>{
                        std::cref(this->featureImage)
                    }, std::vector<ls::R<const vk::Sampler>>{},
                    std::vector<ls::R<const vk::Buffer>>{
                        std::cref(this->parameterBuffer)
                    }
                );
            }
            this->reconstructionDescriptors.emplace(
                vk, this->descriptorPool, this->reconstruction,
                std::vector<ls::R<const vk::Image>>{
                    std::cref(this->featureImage),
                    std::cref(this->sourceImage),
                },
                std::vector<ls::R<const vk::Image>>{
                    std::cref(this->reconstructedImage)
                },
                std::vector<ls::R<const vk::Sampler>>{
                    std::cref(this->sampler)
                },
                std::vector<ls::R<const vk::Buffer>>{
                    std::cref(this->parameterBuffer)
                }
            );
        }

        [[nodiscard]] const vk::Image& input() const override {
            return this->sourceImage;
        }
        [[nodiscard]] const vk::Image& output() const override {
            return this->reconstructedImage;
        }
        [[nodiscard]] uint32_t modelVariant() const override {
            return this->variant;
        }

        void configureDirectOutputs(const vk::Vulkan& vk,
                const std::span<const std::reference_wrapper<const vk::Image>>
                    outputs) override {
            std::optional<vk::DescriptorPool> replacementPool;
            std::vector<vk::DescriptorSet> replacementSets;
            std::vector<VkImage> replacementHandles;
            if (!outputs.empty()) {
                const auto count = static_cast<uint32_t>(outputs.size());
                replacementPool.emplace(vk, vk::Limits{
                    .sets = count,
                    .uniform_buffers = count,
                    .samplers = count,
                    .sampled_images = count * 2,
                    .storage_images = count,
                });
                replacementSets.reserve(outputs.size());
                replacementHandles.reserve(outputs.size());
                for (const auto& output : outputs) {
                    replacementSets.emplace_back(
                        vk, *replacementPool, this->reconstruction,
                        std::vector<ls::R<const vk::Image>>{
                            std::cref(this->featureImage),
                            std::cref(this->sourceImage),
                        },
                        std::vector<ls::R<const vk::Image>>{
                            std::cref(output.get())
                        },
                        std::vector<ls::R<const vk::Sampler>>{
                            std::cref(this->sampler)
                        },
                        std::vector<ls::R<const vk::Buffer>>{
                            std::cref(this->parameterBuffer)
                        }
                    );
                    replacementHandles.push_back(output.get().handle());
                }
            }

            this->directDescriptorSets.clear();
            this->directDescriptorPool.reset();
            this->directDescriptorPool = std::move(replacementPool);
            this->directDescriptorSets = std::move(replacementSets);
            this->directOutputs = std::move(replacementHandles);
        }
        void clearDirectOutputs() override {
            this->directDescriptorSets.clear();
            this->directDescriptorPool.reset();
            this->directOutputs.clear();
        }
        [[nodiscard]] size_t directOutputCount() const override {
            return this->directOutputs.size();
        }
        [[nodiscard]] bool hasDirectOutput(
                const VkImage image) const override {
            return directOutputIndex(this->directOutputs, image).has_value();
        }

        bool configureDirectPresentationOutputs(const vk::Vulkan& vk,
                const std::span<const VkImage> images,
                const VkFormat format) override {
            // LS1 always runs FP32 arithmetic.
            if (this->reconstructionDirectCode.empty() ||
                    !directSpatialPresentationFormatCompatible(
                        this->workingFormat, format, false))
                return false;
            if (images.empty()) {
                this->presentation.clear();
                return true;
            }
            if (!this->presentationReconstruction)
                this->presentationReconstruction.emplace(
                    vk, this->reconstructionDirectCode, 2, 1, 1, 1);
            const std::array sampled{
                this->featureImage.imageview(), this->sourceImage.imageview(),
            };
            this->presentation.configure(vk, images, format,
                *this->presentationReconstruction, &this->parameterBuffer,
                this->sampler, sampled);
            return true;
        }
        void clearDirectPresentationOutputs() override {
            this->presentation.clear();
        }
        [[nodiscard]] size_t directPresentationOutputCount() const override {
            return this->presentation.images.size();
        }
        [[nodiscard]] bool hasDirectPresentationOutput(
                const VkImage image) const override {
            return this->presentation.index(image).has_value();
        }
        void recordDirectPresentation(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer,
                const VkImage target, const VkImageLayout initialLayout,
                const VkImageLayout finalLayout) const override {
            this->recordWithInput(vk, commandBuffer, VK_NULL_HANDLE, false,
                false, target, initialLayout, finalLayout);
        }

        void recordCompute(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer,
                const VkImage directOutput) const override {
            recordWithInput(vk, commandBuffer, directOutput, false);
        }
        /// A presentation target replaces the private output with a bound
        /// swapchain image, moved from presentationInitialLayout to
        /// presentationFinalLayout.
        void recordWithInput(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer,
                const VkImage directOutput, const bool shaderInput,
                const bool shaderOutput = false,
                const VkImage presentationTarget = VK_NULL_HANDLE,
                const VkImageLayout presentationInitialLayout =
                    VK_IMAGE_LAYOUT_UNDEFINED,
                const VkImageLayout presentationFinalLayout =
                    VK_IMAGE_LAYOUT_UNDEFINED) const {
            const auto presentationIndex = presentationTarget == VK_NULL_HANDLE
                ? std::optional<size_t>{}
                : this->presentation.index(presentationTarget);
            if (presentationTarget != VK_NULL_HANDLE && !presentationIndex)
                throw ls::vulkan_error("spatial presentation target is not bound");
            const auto directIndex = directOutput == VK_NULL_HANDLE
                ? std::optional<size_t>{}
                : directOutputIndex(this->directOutputs, directOutput);
            const VkImage outputImage = presentationIndex ? presentationTarget
                : directIndex ? directOutput : this->reconstructedImage.handle();
            const auto& outputDescriptors = directIndex
                ? this->directDescriptorSets.at(*directIndex)
                : *this->reconstructionDescriptors;
            std::array<VkImageMemoryBarrier, 5> initialBarriers{};
            size_t initialBarrierCount = 0;
            initialBarriers.at(initialBarrierCount++) = imageBarrier(
                this->sourceImage.handle(),
                shaderInput ? VK_ACCESS_SHADER_WRITE_BIT : VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_ACCESS_SHADER_READ_BIT,
                shaderInput ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_GENERAL
            );
            initialBarriers.at(initialBarrierCount++) = imageBarrier(
                this->featureImage.handle(), VK_ACCESS_NONE,
                VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_GENERAL
            );
            initialBarriers.at(initialBarrierCount++) = imageBarrier(
                outputImage, VK_ACCESS_NONE,
                VK_ACCESS_SHADER_WRITE_BIT,
                presentationIndex ? presentationInitialLayout
                                  : VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_GENERAL
            );
            if (!this->performance) {
                initialBarriers.at(initialBarrierCount++) = imageBarrier(
                    this->intermediateA->handle(), VK_ACCESS_NONE,
                    VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_GENERAL
                );
                initialBarriers.at(initialBarrierCount++) = imageBarrier(
                    this->intermediateB->handle(), VK_ACCESS_NONE,
                    VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_GENERAL
                );
            }
            vk.df().CmdPipelineBarrier(
                commandBuffer,
                shaderInput ? VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                0, nullptr, 0, nullptr,
                static_cast<uint32_t>(initialBarrierCount),
                initialBarriers.data()
            );

            bindAndDispatch(
                vk, commandBuffer, this->stage1,
                *this->stage1Descriptors, this->sourceSize
            );
            if (!this->performance) {
                this->shaderWriteToReadBarrier(
                    vk, commandBuffer, this->intermediateA->handle()
                );
                bindAndDispatch(
                    vk, commandBuffer, *this->stage2,
                    *this->stage2Descriptors, this->sourceSize
                );
                this->shaderWriteToReadBarrier(
                    vk, commandBuffer, this->intermediateB->handle()
                );
                bindAndDispatch(
                    vk, commandBuffer, *this->stage3,
                    *this->stage3Descriptors, this->sourceSize
                );
            }
            this->shaderWriteToReadBarrier(
                vk, commandBuffer, this->featureImage.handle()
            );
            if (presentationIndex) {
                bindAndDispatch(
                    vk, commandBuffer, *this->presentationReconstruction,
                    this->presentation.sets.at(*presentationIndex),
                    this->presentationSize
                );
                const auto presentBarrier = imageBarrier(
                    outputImage, VK_ACCESS_SHADER_WRITE_BIT,
                    VK_ACCESS_MEMORY_READ_BIT, VK_IMAGE_LAYOUT_GENERAL,
                    presentationFinalLayout
                );
                vk.df().CmdPipelineBarrier(
                    commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr,
                    0, nullptr, 1, &presentBarrier
                );
                return;
            }
            bindAndDispatch(
                vk, commandBuffer, this->reconstruction,
                outputDescriptors, this->presentationSize
            );

            const auto outputBarrier = imageBarrier(
                outputImage, VK_ACCESS_SHADER_WRITE_BIT,
                shaderOutput ? VK_ACCESS_SHADER_READ_BIT : VK_ACCESS_TRANSFER_READ_BIT,
                VK_IMAGE_LAYOUT_GENERAL,
                shaderOutput ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
            );
            vk.df().CmdPipelineBarrier(
                commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                shaderOutput ? VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT,
                0, 0, nullptr, 0, nullptr,
                1, &outputBarrier
            );
        }

    private:
        static void shaderWriteToReadBarrier(const vk::Vulkan& vk,
                const VkCommandBuffer commandBuffer, const VkImage image) {
            const auto barrier = imageBarrier(
                image, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL
            );
            vk.df().CmdPipelineBarrier(
                commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                0, nullptr, 0, nullptr, 1, &barrier
            );
        }

        VkExtent2D sourceSize{};
        VkExtent2D presentationSize{};
        bool performance{false};
        uint32_t variant{0};
        vk::Image sourceImage;
        std::optional<vk::Image> intermediateA;
        std::optional<vk::Image> intermediateB;
        vk::Image featureImage;
        vk::Image reconstructedImage;
        vk::Shader stage1;
        std::optional<vk::Shader> stage2;
        std::optional<vk::Shader> stage3;
        vk::Shader reconstruction;
        vk::DescriptorPool descriptorPool;
        vk::Sampler sampler;
        vk::Buffer parameterBuffer;
        std::optional<vk::DescriptorSet> stage1Descriptors;
        std::optional<vk::DescriptorSet> stage2Descriptors;
        std::optional<vk::DescriptorSet> stage3Descriptors;
        std::optional<vk::DescriptorSet> reconstructionDescriptors;
        std::optional<vk::DescriptorPool> directDescriptorPool;
        std::vector<vk::DescriptorSet> directDescriptorSets;
        std::vector<VkImage> directOutputs;
        VkFormat workingFormat;
        std::vector<uint8_t> reconstructionDirectCode;
        std::optional<vk::Shader> presentationReconstruction;
        PresentationTargets presentation;
    };
    // LS1's feature network operates on bounded display code values. Keep its
    // HDR input/output at RGBA16F precision and convert linear scRGB around the
    // network instead of clipping highlights into an SDR UNORM image.
    class ScRgbLs1Pipeline final : public Pipeline {
    public:
        ScRgbLs1Pipeline(const vk::Vulkan& vk, VkExtent2D source,
                VkExtent2D presentation, const mako::backend::Ls1ShaderSet& payloads) :
            sourceSize(source), presentationSize(presentation),
            inner(vk, source, presentation, payloads, VK_FORMAT_R16G16B16A16_SFLOAT, true),
            sourceImage(vk, source, VK_FORMAT_R16G16B16A16_SFLOAT,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT),
            outputImage(vk, presentation, VK_FORMAT_R16G16B16A16_SFLOAT,
                VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT),
            encode(vk, mako::backend::hdrColorConversionShader(true), 1, 1, 0, 1),
            decode(vk, mako::backend::hdrColorConversionShader(false), 1, 1, 0, 1),
            pool(vk, {.sets = 2, .samplers = 2, .sampled_images = 2, .storage_images = 2}),
            sampler(vk, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_COMPARE_OP_NEVER, false),
            encodeSet(vk, pool, encode,
                {std::cref(sourceImage)}, {std::cref(inner.input())}, {std::cref(sampler)}, {}),
            decodeSet(vk, pool, decode,
                {std::cref(inner.output())}, {std::cref(outputImage)}, {std::cref(sampler)}, {}) {}

        const vk::Image& input() const override { return sourceImage; }
        const vk::Image& output() const override { return outputImage; }
        uint32_t modelVariant() const override { return inner.modelVariant(); }
        void configureDirectOutputs(const vk::Vulkan& vk,
                std::span<const std::reference_wrapper<const vk::Image>> outputs) override {
            std::optional<vk::DescriptorPool> replacementPool;
            std::vector<vk::DescriptorSet> replacementSets;
            std::vector<VkImage> replacementHandles;
            if (!outputs.empty()) {
                const auto count = static_cast<uint32_t>(outputs.size());
                replacementPool.emplace(vk, vk::Limits{
                    .sets = count, .samplers = count,
                    .sampled_images = count, .storage_images = count,
                });
                replacementSets.reserve(outputs.size());
                replacementHandles.reserve(outputs.size());
                for (const auto& output : outputs) {
                    replacementSets.emplace_back(vk, *replacementPool, decode,
                        std::vector<ls::R<const vk::Image>>{std::cref(inner.output())},
                        std::vector<ls::R<const vk::Image>>{std::cref(output.get())},
                        std::vector<ls::R<const vk::Sampler>>{std::cref(sampler)},
                        std::vector<ls::R<const vk::Buffer>>{});
                    replacementHandles.push_back(output.get().handle());
                }
            }
            clearDirectOutputs();
            directDescriptorPool = std::move(replacementPool);
            directDescriptorSets = std::move(replacementSets);
            directOutputs = std::move(replacementHandles);
        }
        void clearDirectOutputs() override {
            directDescriptorSets.clear();
            directDescriptorPool.reset();
            directOutputs.clear();
        }
        size_t directOutputCount() const override { return directOutputs.size(); }
        bool hasDirectOutput(VkImage image) const override {
            return directOutputIndex(directOutputs, image).has_value();
        }

        bool configureDirectPresentationOutputs(const vk::Vulkan& vk,
                std::span<const VkImage> images, VkFormat format) override {
            // The decode pass writes rgba16f, the scRGB swapchain's format.
            if (format != VK_FORMAT_R16G16B16A16_SFLOAT)
                return false;
            if (images.empty()) {
                presentation.clear();
                return true;
            }
            const std::array sampled{inner.output().imageview()};
            presentation.configure(vk, images, format, decode, nullptr, sampler, sampled);
            return true;
        }
        void clearDirectPresentationOutputs() override { presentation.clear(); }
        size_t directPresentationOutputCount() const override { return presentation.images.size(); }
        bool hasDirectPresentationOutput(VkImage image) const override {
            return presentation.index(image).has_value();
        }
        void recordDirectPresentation(const vk::Vulkan& vk, VkCommandBuffer commandBuffer,
                VkImage target, VkImageLayout initialLayout,
                VkImageLayout finalLayout) const override {
            const auto index = presentation.index(target);
            if (!index)
                throw ls::vulkan_error("spatial presentation target is not bound");
            recordInto(vk, commandBuffer, target, presentation.sets.at(*index), initialLayout,
                VK_ACCESS_MEMORY_READ_BIT, finalLayout, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
        }
        void recordCompute(const vk::Vulkan& vk, VkCommandBuffer commandBuffer,
                VkImage directOutput) const override {
            const auto directIndex = directOutputIndex(directOutputs, directOutput);
            const auto destination = directIndex ? directOutput : outputImage.handle();
            const auto descriptors = directIndex
                ? directDescriptorSets.at(*directIndex).handle() : decodeSet.handle();
            recordInto(vk, commandBuffer, destination, descriptors, VK_IMAGE_LAYOUT_UNDEFINED,
                VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_PIPELINE_STAGE_TRANSFER_BIT);
        }
    private:
        void recordInto(const vk::Vulkan& vk, VkCommandBuffer commandBuffer,
                VkImage destination, VkDescriptorSet descriptors, VkImageLayout initialLayout,
                VkAccessFlags finalAccess, VkImageLayout finalLayout,
                VkPipelineStageFlags finalStage) const {
            const std::array inputBarriers{
                imageBarrier(sourceImage.handle(), VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_IMAGE_LAYOUT_GENERAL),
                imageBarrier(inner.input().handle(), VK_ACCESS_NONE,
                    VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_GENERAL),
            };
            vk.df().CmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
                inputBarriers.size(), inputBarriers.data());
            dispatch(vk, commandBuffer, encode, encodeSet.handle(), sourceSize);
            inner.recordWithInput(vk, commandBuffer, VK_NULL_HANDLE, true, true);
            const auto outputBarrier = imageBarrier(destination, VK_ACCESS_NONE,
                VK_ACCESS_SHADER_WRITE_BIT, initialLayout, VK_IMAGE_LAYOUT_GENERAL);
            vk.df().CmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
                1, &outputBarrier);
            // Decode directly into the exported source when provisioned, just
            // like the other scalers. The normal fallback image remains owned
            // for FG-off and resource-replacement transitions.
            dispatch(vk, commandBuffer, decode, descriptors, presentationSize);
            const auto finalBarrier = imageBarrier(destination, VK_ACCESS_SHADER_WRITE_BIT,
                finalAccess, VK_IMAGE_LAYOUT_GENERAL, finalLayout);
            vk.df().CmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                finalStage, 0, 0, nullptr, 0, nullptr, 1, &finalBarrier);
        }
        static void dispatch(const vk::Vulkan& vk, VkCommandBuffer commandBuffer,
                const vk::Shader& shader, VkDescriptorSet descriptor, VkExtent2D extent) {
            vk.df().CmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, shader.pipeline());
            vk.df().CmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                shader.pipelinelayout(), 0, 1, &descriptor, 0, nullptr);
            vk.df().CmdDispatch(commandBuffer, (extent.width + 7) / 8, (extent.height + 7) / 8, 1);
        }
        VkExtent2D sourceSize;
        VkExtent2D presentationSize;
        Ls1Pipeline inner;
        vk::Image sourceImage;
        vk::Image outputImage;
        vk::Shader encode;
        vk::Shader decode;
        vk::DescriptorPool pool;
        vk::Sampler sampler;
        vk::DescriptorSet encodeSet;
        vk::DescriptorSet decodeSet;
        std::optional<vk::DescriptorPool> directDescriptorPool;
        std::vector<vk::DescriptorSet> directDescriptorSets;
        std::vector<VkImage> directOutputs;
        PresentationTargets presentation;
    };
}

class SpatialScaler::Implementation {
public:
    Implementation(const vk::Vulkan& vk,
            const VkExtent2D sourceExtent,
            const VkExtent2D presentationExtent,
            const VkFormat workingFormat,
            const ls::ScalingMethod requested,
            const float sharpness, const bool antiAliasingRequested,
            const std::optional<std::filesystem::path>& shaderDllPath,
            const bool fp16Requested, const mako::backend::FrameEncoding encoding,
            const bool hdrReducedPrecision, const bool linearSource) :
        sourceSize(sourceExtent),
        presentationSize(presentationExtent),
        requested(requested),
        active(requested),
        antiAliasingRequested(antiAliasingRequested) {
        const bool packedSupported = hdrReducedPrecision &&
            (encoding == mako::backend::FrameEncoding::Hdr10Pq ||
             encoding == mako::backend::FrameEncoding::Hdr10PqPacked) &&
            vk.supportsOptimalTilingFormatFeatures(
                VK_FORMAT_A2B10G10R10_UNORM_PACK32,
                VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT |
                    VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                    VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT);
        const auto inputFormat = hdrScalingInputFormat(
            encoding, workingFormat, hdrReducedPrecision, packedSupported);
        if (encoding == mako::backend::FrameEncoding::Hdr10Pq ||
                encoding == mako::backend::FrameEncoding::Hdr10PqPacked) {
            std::clog << "MAKO Renderer: HDR scaling precision: input_format="
                      << inputFormat << "; output_format=" << workingFormat
                      << "; compact_input=" << (inputFormat != workingFormat) << '\n';
        }
        // The spatial role is constructed at the scaling-engine startup
        // boundary, while model selection remains live. Prime the immutable
        // DLL archive here so the first later LS1 selection does not place
        // file hashing and structural inspection inside vkQueuePresentKHR.
        // Native Resolution and MAKO do not depend on the licensed input, so
        // a missing or incompatible DLL must not prevent their construction.
        if (shaderDllPath && !ls::licensedScalingModelRequested(requested)) {
            try {
                static_cast<void>(
                    mako::backend::inspectLosslessDll(*shaderDllPath)
                );
            } catch (const std::exception&) {
            }
        }
        if (requested == ls::ScalingMethod::Native) {
            this->pipeline = std::make_unique<NativeResolutionPipeline>(
                vk, sourceExtent, presentationExtent, workingFormat, inputFormat
            );
            return;
        }
        const bool ls1Requested =
            ls::licensedScalingModelRequested(requested);
        if (ls1Requested) {
            try {
                if (!shaderDllPath)
                    throw ls::error("Lossless.dll was not found");
                const auto mode = requested == ls::ScalingMethod::Ls1Performance
                    ? mako::backend::Ls1Mode::Performance
                    : mako::backend::Ls1Mode::Quality;
                auto payloads = mako::backend::loadLs1ShaderSet(
                    *shaderDllPath, mode, sharpness, workingFormat == VK_FORMAT_R16G16B16A16_SFLOAT
                );
                this->translatorPath = payloads.translator;
                this->dllSha256 = payloads.dllSha256;
                this->resourceLayoutSha256 = payloads.resourceLayoutSha256;
                if (encoding == mako::backend::FrameEncoding::ScRgbLinear) {
                    this->pipeline = std::make_unique<ScRgbLs1Pipeline>(
                        vk, sourceExtent, presentationExtent, payloads);
                } else {
                    this->pipeline = std::make_unique<Ls1Pipeline>(
                        vk, sourceExtent, presentationExtent, payloads, workingFormat,
                        false, inputFormat);
                }
                return;
            } catch (const std::exception& error) {
                this->fallback = error.what();
                this->active = ls::ScalingMethod::Mako;
            }
        }
        // Cross12 is an SDR RGBA8 exact p/(p-1) method (2x, 3:2, 4:3, 5:4,
        // 6:5). Geometry or format outside that contract, a setup failure, or
        // an unavailable shader keeps the generic MAKO reconstruction path and
        // records why. The 3:2 pair kernel has an FP16 colour variant; the
        // other exact ratios stay FP32 because their FP16 variants measured
        // slightly slower on the Radeon 680M.
        if (requested == ls::ScalingMethod::Cross12 ||
                requested == ls::ScalingMethod::Cross12Smaa) {
            const bool sdrRgba8 =
                encoding == mako::backend::FrameEncoding::Sdr8 &&
                workingFormat == VK_FORMAT_R8G8B8A8_UNORM &&
                inputFormat == VK_FORMAT_R8G8B8A8_UNORM;
            const auto cross12Period = cross12RatioPeriod(
                sourceExtent, presentationExtent);
            if (!sdrRgba8 || !cross12Period) {
                this->fallback =
                    "Cross12 requires SDR RGBA8 source and presentation images "
                    "at an exact 2x, 3:2, 4:3, 5:4 or 6:5 scale";
            } else {
                const bool cross12Fp16 =
                    fp16Requested && vk.supportsFP16() &&
                    *cross12Period == 3;
                try {
                    this->pipeline = std::make_unique<Cross12Pipeline>(
                        vk, sourceExtent, presentationExtent,
                        requested == ls::ScalingMethod::Cross12Smaa,
                        cross12Fp16, *cross12Period, sharpness
                    );
                    this->fp16 = cross12Fp16;
                    return;
                } catch (const std::exception& error) {
                    this->fallback = error.what();
                }
            }
            this->active = ls::ScalingMethod::Mako;
        }
        // LS1 always uses FP32. The global precision choice applies to MAKO
        // Scaler, including fallback from LS1 or Cross12.
        if (fp16Requested && !vk.supportsFP16()) {
            this->active = ls::ScalingMethod::Native;
            if (!this->fallback.empty())
                this->fallback += "; ";
            this->fallback += "scaling FP16 requested but shaderFloat16 is not enabled on the application device; Native Resolution blit is active; select FP32 for compute scaling";
            // The lower swapchain may already have presentation-sized images.
            // Preserve reconstruction of the source rectangle rather than
            // exposing an incomplete real frame or substituting FP32 compute.
            this->pipeline = std::make_unique<NativeResolutionPipeline>(
                vk, sourceExtent, presentationExtent, workingFormat, inputFormat);
            return;
        }
        this->fp16 = fp16Requested;
        // Anti-aliasing belongs to a requested MAKO Scaler, never to the one
        // that stands in for a failed LS1 model.
        this->pipeline = std::make_unique<MakoPipeline>(
            vk, sourceExtent, presentationExtent, workingFormat, sharpness,
            fp16Requested, inputFormat,
            antiAliasingRequested && requested == ls::ScalingMethod::Mako, encoding,
            linearSource
        );
    }

    /// Why requested anti-aliasing is not running, as a stable code and a
    /// detail for logs; both are empty when it runs or was not requested.
    [[nodiscard]] std::string_view antiAliasingInactiveReason() const {
        if (!this->antiAliasingRequested || this->pipeline->antiAliasingActive())
            return {};
        if (this->requested != ls::ScalingMethod::Mako)
            return "method";
        if (this->active != ls::ScalingMethod::Mako)
            return "scaler-unavailable";
        return this->pipeline->antiAliasingInactiveReason();
    }
    [[nodiscard]] std::string_view antiAliasingFallback() const {
        const auto code = this->antiAliasingInactiveReason();
        if (code == "method")
            return "anti-aliasing runs only with MAKO Scaler";
        if (code == "scaler-unavailable")
            return "MAKO Scaler is unavailable on this device, so Native Resolution runs without anti-aliasing";
        return code.empty() ? std::string_view{} : this->pipeline->antiAliasingFallback();
    }

    VkExtent2D sourceSize{};
    VkExtent2D presentationSize{};
    ls::ScalingMethod requested{ls::ScalingMethod::Mako};
    ls::ScalingMethod active{ls::ScalingMethod::Mako};
    bool antiAliasingRequested{false};
    bool fp16{false};
    std::string fallback;
    std::string translatorPath;
    std::string dllSha256;
    std::string resourceLayoutSha256;
    std::unique_ptr<Pipeline> pipeline;
};

SpatialScaler::SpatialScaler(const vk::Vulkan& vk,
        const VkExtent2D sourceExtent,
        const VkExtent2D presentationExtent,
        const VkFormat workingFormat,
        const ls::ScalingMethod requestedMethod,
        const float sharpness, const bool antiAliasingRequested,
        const std::optional<std::filesystem::path>& shaderDllPath,
        const bool fp16Requested, const mako::backend::FrameEncoding encoding,
        const bool hdrReducedPrecision, const bool linearSource) :
    implementation(std::make_unique<Implementation>(
        vk, sourceExtent, presentationExtent, workingFormat,
        requestedMethod, sharpness, antiAliasingRequested, shaderDllPath,
        fp16Requested, encoding, hdrReducedPrecision, linearSource
    )) {}

SpatialScaler::~SpatialScaler() = default;
SpatialScaler::SpatialScaler(SpatialScaler&&) noexcept = default;
SpatialScaler& SpatialScaler::operator=(SpatialScaler&&) noexcept = default;

void SpatialScaler::configureDirectFrameGenerationOutputs(
        const vk::Vulkan& vk,
        const std::span<
            const std::reference_wrapper<const vk::Image>> outputs) {
    for (const auto& output : outputs) {
        const auto extent = output.get().getExtent();
        if (extent.width != this->implementation->presentationSize.width ||
                extent.height !=
                    this->implementation->presentationSize.height) {
            throw ls::vulkan_error(
                "direct Frame Generation output extent does not match "
                "spatial presentation extent"
            );
        }
    }
    this->implementation->pipeline->configureDirectOutputs(vk, outputs);
}

void SpatialScaler::clearDirectFrameGenerationOutputs() {
    this->implementation->pipeline->clearDirectOutputs();
}

size_t SpatialScaler::directFrameGenerationOutputCount() const {
    return this->implementation->pipeline->directOutputCount();
}

bool SpatialScaler::directPresentationOutputSupported(const vk::Vulkan& vk,
        const VkSwapchainCreateInfoKHR& createInfo,
        const VkImageUsageFlags surfaceUsage, const bool fp16Arithmetic) {
    // Other create flags, including deferred memory allocation, would let a
    // view be created before the image is bound; keep those on the copy path.
    if (!vk.supportsStorageImageWriteWithoutFormat(createInfo.imageFormat) ||
            !directSpatialPresentationFormat(createInfo.imageFormat, fp16Arithmetic) ||
            (surfaceUsage & VK_IMAGE_USAGE_STORAGE_BIT) == 0 ||
            createInfo.imageArrayLayers != 1 ||
            (createInfo.flags & ~VK_SWAPCHAIN_CREATE_MUTABLE_FORMAT_BIT_KHR) != 0 ||
            !vk.fi().GetPhysicalDeviceImageFormatProperties2)
        return false;
    const bool mutableFormat =
        (createInfo.flags & VK_SWAPCHAIN_CREATE_MUTABLE_FORMAT_BIT_KHR) != 0;
    VkImageFormatListCreateInfo formatList{
        .sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO,
    };
    bool hasFormatList = false;
    for (auto* node = static_cast<const VkBaseInStructure*>(createInfo.pNext);
            node; node = node->pNext) {
        if (node->sType == VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO) {
            const auto& list = *reinterpret_cast<const VkImageFormatListCreateInfo*>(node);
            formatList.viewFormatCount = list.viewFormatCount;
            formatList.pViewFormats = list.pViewFormats;
            hasFormatList = true;
            break;
        }
    }
    const VkPhysicalDeviceImageFormatInfo2 imageInfo{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2,
        .pNext = hasFormatList ? &formatList : nullptr,
        .format = createInfo.imageFormat,
        .type = VK_IMAGE_TYPE_2D,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = createInfo.imageUsage | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_STORAGE_BIT,
        .flags = mutableFormat
            ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT
            : 0U,
    };
    VkImageFormatProperties2 properties{
        .sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2,
    };
    return vk.fi().GetPhysicalDeviceImageFormatProperties2(
        vk.physdev(), &imageInfo, &properties) == VK_SUCCESS &&
        directSpatialPresentationImageSupported(
            createInfo.imageExtent, properties.imageFormatProperties);
}

size_t SpatialScaler::configureDirectPresentationOutputs(const vk::Vulkan& vk,
        const std::span<const VkImage> images, const VkFormat format) {
    auto& pipeline = *this->implementation->pipeline;
    // Reconstruction passes write a format-less storage view; Native
    // Resolution blits, which needs only transfer usage.
    const bool blit =
        this->implementation->active == ls::ScalingMethod::Native;
    if ((!blit && !vk.supportsStorageImageWriteWithoutFormat(format)) ||
            !pipeline.configureDirectPresentationOutputs(vk, images, format)) {
        pipeline.clearDirectPresentationOutputs();
        return 0;
    }
    return pipeline.directPresentationOutputCount();
}

void SpatialScaler::clearDirectPresentationOutputs() {
    this->implementation->pipeline->clearDirectPresentationOutputs();
}

size_t SpatialScaler::directPresentationOutputCount() const {
    return this->implementation->pipeline->directPresentationOutputCount();
}

VkExtent2D SpatialScaler::sourceExtent() const {
    return this->implementation->sourceSize;
}

VkExtent2D SpatialScaler::presentationExtent() const {
    return this->implementation->presentationSize;
}

ls::ScalingMethod SpatialScaler::requestedMethod() const {
    return this->implementation->requested;
}

ls::ScalingMethod SpatialScaler::activeMethod() const {
    return this->implementation->active;
}

std::string_view SpatialScaler::fallbackReason() const {
    return this->implementation->fallback;
}

bool SpatialScaler::antiAliasingRequested() const {
    return this->implementation->antiAliasingRequested;
}

bool SpatialScaler::lookupTableUploadPending() const {
    return this->implementation->pipeline->lookupTableUploadPending();
}

void SpatialScaler::lookupTablesUploaded() {
    this->implementation->pipeline->lookupTablesUploaded();
}

bool SpatialScaler::antiAliasingActive() const {
    return this->implementation->pipeline->antiAliasingActive();
}

std::string_view SpatialScaler::antiAliasingInactiveReason() const {
    return this->implementation->antiAliasingInactiveReason();
}

std::string_view SpatialScaler::antiAliasingFallbackReason() const {
    return this->implementation->antiAliasingFallback();
}

std::string_view SpatialScaler::precisionName() const {
    if (this->implementation->active == ls::ScalingMethod::Native)
        return "blit";
    return this->implementation->fp16 ? "fp16" : "fp32";
}

uint32_t SpatialScaler::ls1ModelVariant() const {
    return this->implementation->pipeline->modelVariant();
}

std::string_view SpatialScaler::ls1Translator() const {
    return this->implementation->translatorPath;
}

std::string_view SpatialScaler::ls1DllSha256() const {
    return this->implementation->dllSha256;
}

std::string_view SpatialScaler::ls1ResourceLayoutSha256() const {
    return this->implementation->resourceLayoutSha256;
}

void SpatialScaler::record(const vk::Vulkan& vk,
        const vk::CommandBuffer& commandBuffer,
        const VkImage applicationImage,
        const VkImage frameGenerationSource,
        const VkImageLayout applicationLayout) const {
    const auto handle = commandBuffer.handle();
    const auto& pipeline = *this->implementation->pipeline;
    recordSourceCopy(vk, handle, applicationImage, applicationLayout,
        pipeline.input(), this->implementation->sourceSize);
    if (frameGenerationSource == VK_NULL_HANDLE &&
            pipeline.hasDirectPresentationOutput(applicationImage)) {
        // The source copy has just read this image. Transition it from that
        // layout: discarding it as UNDEFINED re-initialises its compression
        // metadata, which on RADV left 8x8 blocks of LS1 output reading as
        // cleared to zero.
        pipeline.recordDirectPresentation(vk, handle, applicationImage,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, applicationLayout);
        return;
    }

    const bool directFrameGenerationOutput =
        frameGenerationSource != VK_NULL_HANDLE &&
        this->implementation->pipeline->hasDirectOutput(
            frameGenerationSource
        );
    this->implementation->pipeline->recordCompute(
        vk, handle,
        directFrameGenerationOutput
            ? frameGenerationSource : VK_NULL_HANDLE
    );

    std::array<VkImageMemoryBarrier, 2> outputBarriers{};
    size_t outputBarrierCount = 0;
    outputBarriers.at(outputBarrierCount++) = imageBarrier(
        applicationImage, VK_ACCESS_TRANSFER_READ_BIT,
        VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
    );
    if (frameGenerationSource != VK_NULL_HANDLE &&
            !directFrameGenerationOutput) {
        outputBarriers.at(outputBarrierCount++) = imageBarrier(
            frameGenerationSource, VK_ACCESS_NONE,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
        );
    }
    vk.df().CmdPipelineBarrier(
        handle, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
            VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr,
        static_cast<uint32_t>(outputBarrierCount), outputBarriers.data()
    );

    const auto presentationCopy = blitRegion(
        this->implementation->presentationSize,
        this->implementation->presentationSize
    );
    if (frameGenerationSource != VK_NULL_HANDLE &&
            !directFrameGenerationOutput) {
        vk.df().CmdBlitImage(
            handle, this->implementation->pipeline->output().handle(),
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            frameGenerationSource, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1, &presentationCopy, VK_FILTER_NEAREST
        );
    }
    vk.df().CmdBlitImage(
        handle,
        directFrameGenerationOutput
            ? frameGenerationSource
            : this->implementation->pipeline->output().handle(),
        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        applicationImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        1, &presentationCopy, VK_FILTER_NEAREST
    );

    if (frameGenerationSource != VK_NULL_HANDLE)
        vk::releaseExternalImage(vk, handle, frameGenerationSource,
            VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
            directFrameGenerationOutput ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                        : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

    const auto applicationBarrier = imageBarrier(
        applicationImage, VK_ACCESS_TRANSFER_WRITE_BIT,
        VK_ACCESS_MEMORY_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        applicationLayout
    );
    vk.df().CmdPipelineBarrier(
        handle, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0,
        0, nullptr, 0, nullptr, 1, &applicationBarrier
    );
}

void SpatialScaler::recordSourceToPresentation(const vk::Vulkan& vk,
        const vk::CommandBuffer& commandBuffer,
        const VkImage sourceImage, const VkImage presentationImage,
        const VkImageLayout sourceLayout,
        const VkImageLayout presentationLayout) const {
    const auto handle = commandBuffer.handle();
    const auto& pipeline = *this->implementation->pipeline;
    recordSourceCopy(vk, handle, sourceImage, sourceLayout,
        pipeline.input(), this->implementation->sourceSize);
    if (pipeline.hasDirectPresentationOutput(presentationImage)) {
        pipeline.recordDirectPresentation(vk, handle, presentationImage,
            presentationLayout, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        return;
    }

    pipeline.recordCompute(vk, handle);

    const auto presentationBarrier = imageBarrier(
        presentationImage,
        presentationLayout == VK_IMAGE_LAYOUT_UNDEFINED
            ? VK_ACCESS_NONE : VK_ACCESS_MEMORY_READ_BIT,
        VK_ACCESS_TRANSFER_WRITE_BIT, presentationLayout,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
    );
    vk.df().CmdPipelineBarrier(
        handle, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
            VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr,
        1, &presentationBarrier
    );

    const auto presentationCopy = blitRegion(
        this->implementation->presentationSize,
        this->implementation->presentationSize
    );
    vk.df().CmdBlitImage(
        handle, this->implementation->pipeline->output().handle(),
        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        presentationImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        1, &presentationCopy, VK_FILTER_NEAREST
    );

    const auto finalBarrier = imageBarrier(
        presentationImage, VK_ACCESS_TRANSFER_WRITE_BIT,
        VK_ACCESS_MEMORY_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
    );
    vk.df().CmdPipelineBarrier(
        handle, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0,
        0, nullptr, 0, nullptr, 1, &finalBarrier
    );
}
