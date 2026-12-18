/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "gamma0.hpp"
#include "../helpers/utils.hpp"
#include "mako-common/helpers/pointers.hpp"
#include "mako-common/vulkan/command_buffer.hpp"
#include "mako-common/vulkan/image.hpp"
#include "mako-common/vulkan/vulkan.hpp"

#include <cstddef>
#include <vector>

#include <vulkan/vulkan_core.h>

using namespace mako::backend;

Gamma0::Gamma0(const Ctx& ctx, size_t idx,
        const std::vector<std::vector<vk::Image>>& sourceImages,
        const vk::Image& additionalInput, const Gamma0* sharedScratch) {
    const VkExtent2D extent = sourceImages.at(0).at(0).getExtent();

    // create output images
    this->images = sharedScratch ? sharedScratch->images
        : std::make_shared<std::vector<vk::Image>>();
    if (!sharedScratch) {
        this->images->reserve(3);
        for (size_t i = 0; i < 3; i++)
            this->images->emplace_back(ctx.vk, extent, ctx.imageMemoryPool);
    }

    // create descriptor sets
    const auto& shader = (ctx.perf ?
        ctx.shaders.get().lsfg31().performance : ctx.shaders.get().lsfg31().quality).gamma.at(0);
    this->sets.reserve(sourceImages.size());
    for (size_t i = 0; i < sourceImages.size(); i++)
        this->sets.emplace_back(ManagedShaderBuilder()
            .sampleds(sourceImages.at((i + (sourceImages.size() - 1)) % sourceImages.size()))
            .sampleds(sourceImages.at(i % sourceImages.size()))
            .sampled(additionalInput)
            .storages(*this->images)
            .sampler(ctx.bnwSampler)
            .sampler(ctx.eabSampler)
            .buffer(ctx.constantBuffers.at(idx))
            .build(ctx.vk, ctx.pool, shader));

    // store dispatch extents
    this->dispatchExtent = backend::add_shift_extent(extent, 7, 3);
}

void Gamma0::prepare(std::vector<VkImage>& images) const {
    for (const auto& img : *this->images)
        images.push_back(img.handle());
}

void Gamma0::render(const vk::Vulkan& vk, const vk::CommandBuffer& cmd, size_t idx) const {
    this->sets.at(idx % this->sets.size()).dispatch(vk, cmd, dispatchExtent);
}
