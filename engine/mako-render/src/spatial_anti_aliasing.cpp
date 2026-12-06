/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "spatial_anti_aliasing.hpp"

#include "mako-common/helpers/errors.hpp"
#include "shaders/smaa_lookup_tables.hpp"
#include "shaders/smaa_spirv.hpp"
#include "spatial_scaling_policy.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

using namespace mako::layer;

namespace {
    // The weights pass is the only one that branches widely, and it runs
    // only where the edge pass found an edge.
    constexpr uint32_t workgroupSize = 8;

    constexpr VkExtent2D areaTableExtent{
        embedded::smaaAreaTableWidth, embedded::smaaAreaTableHeight};
    constexpr VkExtent2D searchTableExtent{
        embedded::smaaSearchTableWidth, embedded::smaaSearchTableHeight};
    static_assert(embedded::smaaAreaTable.size() ==
        size_t{embedded::smaaAreaTableWidth} * embedded::smaaAreaTableHeight * 2,
        "the SMAA area table is R8G8");
    static_assert(embedded::smaaSearchTable.size() ==
        size_t{embedded::smaaSearchTableWidth} * embedded::smaaSearchTableHeight,
        "the SMAA search table is R8");
    // Memory admission charges one per-pixel allowance for the scaler's
    // source-resolution resources whatever the method, so a live switch never
    // outgrows a proven envelope. MAKO Scaler's largest source image (RGBA16F)
    // plus this stage must stay inside it.
    static_assert(8 + spatialAntiAliasingSourceBytesPerPixel(
            VK_FORMAT_R16G16B16A16_SFLOAT) <=
        variablePresentationSpatialSourceBytesPerPixel,
        "MAKO Scaler anti-aliasing outgrows the spatial source allowance");

    VkImageMemoryBarrier imageBarrier(const VkImage image,
            const VkAccessFlags sourceAccess, const VkAccessFlags destinationAccess,
            const VkImageLayout oldLayout, const VkImageLayout newLayout) {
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

    std::span<const uint32_t> blendShaderFor(const VkFormat format) {
        switch (format) {
            case VK_FORMAT_R8G8B8A8_UNORM:
                return embedded::smaaBlendRgba8Spirv;
            case VK_FORMAT_R16G16B16A16_SFLOAT:
                return embedded::smaaBlendRgba16fSpirv;
            default:
                throw ls::vulkan_error("unsupported SMAA input format");
        }
    }

    void dispatch(const vk::Vulkan& vk, const VkCommandBuffer commandBuffer,
            const vk::Shader& shader, const vk::DescriptorSet& set,
            const VkExtent2D extent) {
        vk.df().CmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE,
            shader.pipeline());
        vk.df().CmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE,
            shader.pipelinelayout(), 0, 1, &set.handle(), 0, nullptr);
        vk.df().CmdDispatch(commandBuffer,
            (extent.width + workgroupSize - 1) / workgroupSize,
            (extent.height + workgroupSize - 1) / workgroupSize, 1);
    }

    void computeBarrier(const vk::Vulkan& vk, const VkCommandBuffer commandBuffer,
            const VkPipelineStageFlags sourceStage,
            const std::span<const VkImageMemoryBarrier> barriers) {
        vk.df().CmdPipelineBarrier(commandBuffer, sourceStage,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
            static_cast<uint32_t>(barriers.size()), barriers.data());
    }
}

SpatialAntiAliasing::SpatialAntiAliasing(const vk::Vulkan& vk,
        const VkExtent2D extent, const vk::Image& input, const VkFormat inputFormat,
        const bool linearInput) :
    extent(extent),
    input(input),
    edges(vk, extent, VK_FORMAT_R8G8B8A8_UNORM,
        VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT),
    weights(vk, extent, VK_FORMAT_R8G8B8A8_UNORM,
        VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT),
    blended(vk, extent, inputFormat,
        VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT),
    areaTable(vk, areaTableExtent, VK_FORMAT_R8G8_UNORM,
        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT),
    searchTable(vk, searchTableExtent, VK_FORMAT_R8_UNORM,
        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT),
    areaStaging(vk, embedded::smaaAreaTable.data(), embedded::smaaAreaTable.size(),
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT),
    searchStaging(vk, embedded::smaaSearchTable.data(),
        embedded::smaaSearchTable.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT),
    edgesShader(vk, linearInput ? std::span<const uint32_t>{embedded::smaaEdgesLinearSpirv}
        : std::span<const uint32_t>{embedded::smaaEdgesSpirv}, 1, 1, 0, 1),
    weightsShader(vk, embedded::smaaWeightsSpirv, 3, 1, 0, 1),
    blendShader(vk, blendShaderFor(inputFormat), 2, 1, 0, 1),
    sampler(vk, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_COMPARE_OP_NEVER, false),
    descriptorPool(vk, vk::Limits{
        .sets = 3,
        .uniform_buffers = 0,
        .samplers = 3,
        .sampled_images = 6,
        .storage_images = 3,
    }),
    edgesSet(vk, this->descriptorPool, this->edgesShader,
        std::vector<ls::R<const vk::Image>>{std::cref(input)},
        std::vector<ls::R<const vk::Image>>{std::cref(this->edges)},
        std::vector<ls::R<const vk::Sampler>>{std::cref(this->sampler)},
        std::vector<ls::R<const vk::Buffer>>{}),
    weightsSet(vk, this->descriptorPool, this->weightsShader,
        std::vector<ls::R<const vk::Image>>{
            std::cref(this->edges), std::cref(this->areaTable),
            std::cref(this->searchTable)},
        std::vector<ls::R<const vk::Image>>{std::cref(this->weights)},
        std::vector<ls::R<const vk::Sampler>>{std::cref(this->sampler)},
        std::vector<ls::R<const vk::Buffer>>{}),
    blendSet(vk, this->descriptorPool, this->blendShader,
        std::vector<ls::R<const vk::Image>>{
            std::cref(input), std::cref(this->weights)},
        std::vector<ls::R<const vk::Image>>{std::cref(this->blended)},
        std::vector<ls::R<const vk::Sampler>>{std::cref(this->sampler)},
        std::vector<ls::R<const vk::Buffer>>{}) {}

void SpatialAntiAliasing::recordLookupTableUpload(const vk::Vulkan& vk,
        const VkCommandBuffer commandBuffer) const {
    // Wait for any earlier weights pass still reading the tables: until the
    // upload is proven resident, an earlier recording that carried it may be
    // in flight.
    const std::array toTransfer{
        imageBarrier(this->areaTable.handle(), VK_ACCESS_NONE,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL),
        imageBarrier(this->searchTable.handle(), VK_ACCESS_NONE,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL),
    };
    vk.df().CmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr,
        static_cast<uint32_t>(toTransfer.size()), toTransfer.data());
    const auto areaCopy = wholeImageCopy(areaTableExtent);
    vk.df().CmdCopyBufferToImage(commandBuffer, this->areaStaging.handle(),
        this->areaTable.handle(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &areaCopy);
    const auto searchCopy = wholeImageCopy(searchTableExtent);
    vk.df().CmdCopyBufferToImage(commandBuffer, this->searchStaging.handle(),
        this->searchTable.handle(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &searchCopy);
    const std::array toSampled{
        imageBarrier(this->areaTable.handle(), VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_GENERAL),
        imageBarrier(this->searchTable.handle(), VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_GENERAL),
    };
    computeBarrier(vk, commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, toSampled);
}

void SpatialAntiAliasing::record(const vk::Vulkan& vk,
        const VkCommandBuffer commandBuffer, const bool uploadLookupTables) const {
    if (uploadLookupTables)
        this->recordLookupTableUpload(vk, commandBuffer);

    // Edge detection reads the copied source; every target pass overwrites
    // all of its pixels, so earlier contents are discarded.
    const std::array edgeBarriers{
        imageBarrier(this->input.handle(), VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_GENERAL),
        imageBarrier(this->edges.handle(), VK_ACCESS_NONE,
            VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_GENERAL),
    };
    computeBarrier(vk, commandBuffer,
        VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        edgeBarriers);
    dispatch(vk, commandBuffer, this->edgesShader, this->edgesSet, this->extent);

    const std::array weightBarriers{
        imageBarrier(this->edges.handle(), VK_ACCESS_SHADER_WRITE_BIT,
            VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_LAYOUT_GENERAL,
            VK_IMAGE_LAYOUT_GENERAL),
        imageBarrier(this->weights.handle(), VK_ACCESS_NONE,
            VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_GENERAL),
    };
    computeBarrier(vk, commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        weightBarriers);
    dispatch(vk, commandBuffer, this->weightsShader, this->weightsSet, this->extent);

    const std::array blendBarriers{
        imageBarrier(this->weights.handle(), VK_ACCESS_SHADER_WRITE_BIT,
            VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_LAYOUT_GENERAL,
            VK_IMAGE_LAYOUT_GENERAL),
        imageBarrier(this->blended.handle(), VK_ACCESS_NONE,
            VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_GENERAL),
    };
    computeBarrier(vk, commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        blendBarriers);
    dispatch(vk, commandBuffer, this->blendShader, this->blendSet, this->extent);
}
