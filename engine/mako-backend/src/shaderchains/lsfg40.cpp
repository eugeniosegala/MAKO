/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "lsfg40.hpp"
#include "../extraction/model_resource_validation.hpp"
#include "../extraction/shader_registry.hpp"
#include "../helpers/managed_shader.hpp"
#include "../helpers/utils.hpp"
#include "mako-common/helpers/errors.hpp"
#include "mako-common/vulkan/buffer.hpp"
#include "mako-common/vulkan/command_buffer.hpp"
#include "mako-common/vulkan/descriptor_pool.hpp"
#include "mako-common/vulkan/image.hpp"
#include "mako-common/vulkan/vulkan.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <cmath>
#include <string>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include <vulkan/vulkan_core.h>

using namespace mako;
using namespace mako::backend;

namespace {
    constexpr VkImageUsageFlags internalUsage = VK_IMAGE_USAGE_STORAGE_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    constexpr uint32_t maximumLevels = 10;
    constexpr uint32_t defaultRefinedLevels = 3;

    uint32_t ceilDivide(const uint32_t value, const uint32_t divisor) {
        return std::max(1U, (value + divisor - 1U) / divisor);
    }

    /// Flow-scaled size at pyramid level `level` (ceil(flow / 2^level)).
    VkExtent2D levelExtent(const VkExtent2D flow, const uint32_t level) {
        return {ceilDivide(flow.width, 1U << level), ceilDivide(flow.height, 1U << level)};
    }

    VkExtent2D scaledExtent(const VkExtent2D flow, const float scale) {
        return {
            std::max(1U, static_cast<uint32_t>(std::ceil(static_cast<float>(flow.width) * scale))),
            std::max(1U, static_cast<uint32_t>(std::ceil(static_cast<float>(flow.height) * scale))),
        };
    }

    /// The largest extent an unbound input or output stands in for: level 2,
    /// or level L when fewer levels exist (401 then writes from level L).
    VkExtent2D helperExtent(const VkExtent2D flow, const uint32_t levels) {
        return levelExtent(flow, std::min(2U, levels));
    }

    VkExtent2D groups(const VkExtent2D extent, const uint32_t x, const uint32_t y) {
        return {ceilDivide(extent.width, x), ceilDivide(extent.height, y)};
    }

    /// The deepest level whose shorter side still spans two texels at the next
    /// level down, as Lossless Scaling sizes its pyramid.
    uint32_t pyramidLevels(const VkExtent2D flow) {
        const uint32_t shorter = std::min(flow.width, flow.height);
        uint32_t levels = maximumLevels;
        while (levels > 1U && ceilDivide(shorter, 1U << (levels + 1U)) < 2U)
            --levels;
        return levels;
    }

    struct PassSpec {
        uint32_t stage;
        std::vector<const vk::Image*> sampled;
        std::vector<const vk::Image*> storage;
        const vk::Buffer* constants{nullptr};
        VkExtent2D groups;
        uint32_t batch{1}; //!< this and the next batch-1 passes are independent
    };

    vk::Image internalImage(const Ctx& ctx, const VkExtent2D extent, const VkFormat format) {
        return {ctx.vk, extent, ctx.imageMemoryPool, format, internalUsage};
    }
}

Lsfg40Graph::Lsfg40Graph(const Ctx& ctx,
        const std::pair<vk::Image, vk::Image>& sourceImages,
        const std::vector<vk::Image>& destImages,
        const VkFormat sourceFormat, const VkFormat destFormat) :
        levelCount(pyramidLevels(ctx.flowExtent)),
        refinedLevels(std::min(defaultRefinedLevels, levelCount)),
        synthesisLevels(levelCount),
        // Lossless Scaling runs its UI detection stages by default.
        uiDetection(true),
        defaults{
            .inputOffset = {0, 0},
            .advancedColorKind = ctx.hdr ? 2U : 0U,
            .hdrSupport = ctx.hdr ? 1U : 0U,
            .resolutionInvScale = ctx.flow,
            .timestamp = 0.5F,
        },
        prepassConstants(ctx.vk, defaults),
        tail0(internalImage(ctx, scaledExtent(ctx.flowExtent, 0.25F), VK_FORMAT_R16_SFLOAT)),
        tail1(internalImage(ctx, scaledExtent(ctx.flowExtent, 0.25F), VK_FORMAT_R16_SFLOAT)),
        // UI detection works at half the flow size: 431 writes both images
        // with a half-size dispatch and 404 samples the mask by coordinate.
        uiMask(internalImage(ctx, scaledExtent(ctx.flowExtent, 0.5F), VK_FORMAT_R8_UNORM)),
        uiHistory(internalImage(ctx, scaledExtent(ctx.flowExtent, 0.5F), VK_FORMAT_R16_SFLOAT)),
        // Unbound inputs and outputs never exceed a quarter of the flow size:
        // the missing pyramid levels (L or deeper), coarser motion and
        // refinement, and the scratch levels below level 1. Only the UI mask,
        // read at half the flow size, needs more when UI detection is off.
        zero(internalImage(ctx, uiDetection ? helperExtent(ctx.flowExtent, levelCount)
            : scaledExtent(ctx.flowExtent, 0.5F), VK_FORMAT_R8G8B8A8_UNORM)),
        sink(internalImage(ctx, helperExtent(ctx.flowExtent, levelCount), VK_FORMAT_R8G8B8A8_UNORM)),
        sinkB(internalImage(ctx, helperExtent(ctx.flowExtent, levelCount), VK_FORMAT_R8G8B8A8_UNORM)) {
    // Every LSFG 4.0 stage writes without a declared storage format.
    for (const auto format : {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R16G16_SFLOAT,
            VK_FORMAT_R16_SFLOAT, VK_FORMAT_R8_UNORM, sourceFormat, destFormat})
        if (!ctx.vk.get().supportsStorageImageWriteWithoutFormat(format))
            throw ls::error("LSFG 4.0 needs format-less storage writes for format " +
                std::to_string(static_cast<int>(format)));
    const VkExtent2D flow = ctx.flowExtent;
    const uint32_t L = this->levelCount;
    const uint32_t R = this->refinedLevels;
    const uint32_t M = this->synthesisLevels;

    const size_t count = destImages.size();
    this->outputConstants.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        auto constants = this->defaults;
        constants.timestamp = static_cast<float>(i + 1) / static_cast<float>(count + 1);
        this->outputConstants.emplace_back(ctx.vk, constants);
    }

    // Reserve every set before taking addresses of its images.
    this->frameCopies.reserve(2);
    for (size_t p = 0; p < 2; ++p)
        this->frameCopies.push_back(internalImage(ctx, ctx.sourceExtent, sourceFormat));
    this->pyramid.reserve(L);
    for (uint32_t l = 0; l < L; ++l)
        this->pyramid.push_back(internalImage(ctx, levelExtent(flow, l), VK_FORMAT_R8G8B8A8_UNORM));
    this->features.reserve(size_t{2} * L * 4);
    for (size_t p = 0; p < 2; ++p)
        for (uint32_t l = 0; l < L; ++l)
            for (size_t k = 0; k < 4; ++k)
                this->features.push_back(internalImage(ctx, levelExtent(flow, l + 2),
                    VK_FORMAT_R8G8B8A8_UNORM));
    this->globalFeatures.reserve(4);
    for (size_t i = 0; i < 4; ++i)
        this->globalFeatures.push_back(internalImage(ctx, scaledExtent(flow, 0.5F),
            VK_FORMAT_R8G8B8A8_UNORM));
    this->scratch.resize(L + 2);
    for (uint32_t u = 0; u < L + 2; ++u) {
        const size_t images = u == 0 ? 6 : 8;
        this->scratch[u].reserve(images);
        for (size_t k = 0; k < images; ++k)
            this->scratch[u].push_back(internalImage(ctx, levelExtent(flow, u + 1),
                VK_FORMAT_R8G8B8A8_UNORM));
    }
    // Feature level l writes eight images at level l+2 of its own.
    this->featureScratch.resize(L);
    for (uint32_t l = 0; l < L; ++l) {
        this->featureScratch[l].reserve(8);
        for (size_t k = 0; k < 8; ++k)
            this->featureScratch[l].push_back(internalImage(ctx, levelExtent(flow, l + 2),
                VK_FORMAT_R8G8B8A8_UNORM));
    }
    // Motion uses scratch levels 1 to L+1; direction B needs its own copy.
    this->scratchB.resize(L + 2);
    for (uint32_t u = 1; u < L + 2; ++u) {
        this->scratchB[u].reserve(8);
        for (size_t k = 0; k < 8; ++k)
            this->scratchB[u].push_back(internalImage(ctx, levelExtent(flow, u + 1),
                VK_FORMAT_R8G8B8A8_UNORM));
    }
    const auto fill = [&](std::vector<vk::Image>& images, const uint32_t levels,
            const VkFormat format) {
        images.reserve(levels);
        for (uint32_t l = 0; l < levels; ++l)
            images.push_back(internalImage(ctx, levelExtent(flow, l + 2), format));
    };
    fill(this->motionA, L, VK_FORMAT_R16G16_SFLOAT);
    fill(this->motionB, L, VK_FORMAT_R16G16_SFLOAT);
    fill(this->refinedA, R, VK_FORMAT_R16G16_SFLOAT);
    fill(this->refinedB, R, VK_FORMAT_R16G16_SFLOAT);
    fill(this->blendA0, M, VK_FORMAT_R16_SFLOAT);
    fill(this->blendA1, M, VK_FORMAT_R16_SFLOAT);
    fill(this->blendB0, M, VK_FORMAT_R16_SFLOAT);
    fill(this->blendB1, M, VK_FORMAT_R16_SFLOAT);

    const auto feature = [this, L](const size_t p, const uint32_t l, const size_t k) {
        return &this->features.at((p * L + l) * 4 + k);
    };
    const auto features4 = [&](const size_t p, const uint32_t l) {
        return std::vector<const vk::Image*>{feature(p, l, 0), feature(p, l, 1),
            feature(p, l, 2), feature(p, l, 3)};
    };
    const auto scratchRange = [this](const uint32_t level, const size_t first, const size_t n) {
        std::vector<const vk::Image*> result;
        for (size_t k = 0; k < n; ++k)
            result.push_back(&this->scratch.at(level).at(first + k));
        return result;
    };
    const auto join = [](std::vector<const vk::Image*> a, const std::vector<const vk::Image*>& b) {
        a.insert(a.end(), b.begin(), b.end());
        return a;
    };
    const auto at = [this](const std::vector<vk::Image>& images, const uint32_t level) {
        return level < images.size() ? &images[level] : &this->zero;
    };
    const auto motionGroups = [flow](const uint32_t level) {
        return groups(levelExtent(flow, level), 8, 4);
    };

    std::array<std::vector<PassSpec>, 2> prepassSpecs;
    std::array<std::vector<PassSpec>, 2> outputSpecs;
    for (size_t p = 0; p < 2; ++p) {
        const size_t q = 1 - p; // the previous real frame
        auto& passes = prepassSpecs.at(p);
        // 401: copy the frame and build pyramid levels 0-6.
        std::vector<const vk::Image*> outputs{&this->frameCopies[p]};
        for (uint32_t l = 0; l < 7; ++l)
            outputs.push_back(l < L ? &this->pyramid[l] : &this->sink);
        passes.push_back({401, {p == 0 ? &sourceImages.first : &sourceImages.second},
            outputs, &this->prepassConstants, groups(ctx.sourceExtent, 64, 64)});
        // 402: continue the pyramid past level 6.
        if (L > 7) {
            std::vector<const vk::Image*> deeper;
            for (uint32_t l = 7; l < 10; ++l)
                deeper.push_back(l < L ? &this->pyramid[l] : &this->sink);
            passes.push_back({402, {&this->pyramid[6]}, deeper, nullptr,
                groups(flow, 512, 512)});
        }
        // Features per level. Each level writes its own half-resolution
        // scratch and private lower-resolution set, so the six steps run
        // across every level at once instead of one level after another.
        {
            std::array<std::vector<PassSpec>, 6> steps;
            for (uint32_t i = 0; i < L; ++i) {
                const uint32_t l = L - 1 - i;
                const auto here = groups(levelExtent(flow, l + 1), 8, 8);
                const auto below = groups(levelExtent(flow, l + 2), 8, 8);
                const auto lower = [this, l](const size_t first, const size_t n) {
                    std::vector<const vk::Image*> result;
                    for (size_t k = 0; k < n; ++k)
                        result.push_back(&this->featureScratch.at(l).at(first + k));
                    return result;
                };
                const auto edges = l == 0
                    ? std::vector<const vk::Image*>{&this->globalFeatures[p * 2], &this->globalFeatures[p * 2 + 1]}
                    : scratchRange(l, 4, 2);
                steps[0].push_back({416, {&this->pyramid[l]}, scratchRange(l, 0, 2), nullptr, here});
                steps[1].push_back({417, scratchRange(l, 0, 2), scratchRange(l, 2, 2), nullptr, here});
                steps[2].push_back({418, scratchRange(l, 0, 4), edges, nullptr, here});
                steps[3].push_back({419, edges, lower(0, 4), nullptr, below});
                steps[4].push_back({420, join(edges, lower(0, 4)), lower(4, 4), nullptr, below});
                steps[5].push_back({421, lower(4, 4), features4(p, l), nullptr, below});
            }
            for (auto& step : steps) {
                step.front().batch = static_cast<uint32_t>(step.size());
                passes.insert(passes.end(), step.begin(), step.end());
            }
        }
        // UI detection at half and quarter flow resolution. It shares no
        // image with the coarsest motion level, so with two or more levels
        // its five steps run beside that level's first five.
        std::vector<PassSpec> uiPasses;
        if (this->uiDetection) {
            const auto half = groups(scaledExtent(flow, 0.5F), 8, 8);
            const auto quarter = groups(scaledExtent(flow, 0.25F), 8, 8);
            uiPasses.push_back({427, {&this->globalFeatures[q * 2], &this->globalFeatures[q * 2 + 1],
                &this->globalFeatures[p * 2], &this->globalFeatures[p * 2 + 1]},
                scratchRange(0, 0, 2), nullptr, half});
            uiPasses.push_back({428, join(scratchRange(0, 0, 2), {&this->uiHistory}),
                scratchRange(1, 2, 2), nullptr, quarter});
            uiPasses.push_back({429, scratchRange(1, 2, 2), scratchRange(1, 0, 2), nullptr, quarter});
            uiPasses.push_back({430, scratchRange(1, 0, 2), scratchRange(1, 2, 2), nullptr, quarter});
            uiPasses.push_back({431, scratchRange(1, 2, 2), {&this->uiMask, &this->uiHistory},
                nullptr, half});
        }
        // Bidirectional motion, coarse to fine: A estimates previous to
        // current, B current to previous. The directions share no written
        // image (B has its own scratch and sink), so each step of A runs
        // beside the same step of B instead of after the whole chain.
        for (uint32_t i = 0; i < L; ++i) {
            const uint32_t l = L - 1 - i;
            const auto direction = [&](const bool forward) {
                const auto& set = forward ? this->scratch : this->scratchB;
                const auto range = [&set](const uint32_t level, const size_t first, const size_t n) {
                    std::vector<const vk::Image*> result;
                    for (size_t k = 0; k < n; ++k)
                        result.push_back(&set.at(level).at(first + k));
                    return result;
                };
                const auto* sinkImage = forward ? &this->sink : &this->sinkB;
                std::vector<PassSpec> out;
                const auto ordered = forward ? join(features4(q, l), features4(p, l))
                    : join(features4(p, l), features4(q, l));
                const auto& motion = forward ? this->motionA : this->motionB;
                const auto& refined = forward ? this->refinedA : this->refinedB;
                const auto& blend0 = forward ? this->blendA0 : this->blendB0;
                const auto& blend1 = forward ? this->blendA1 : this->blendB1;

                out.push_back({405, join(ordered, {at(motion, l + 1)}),
                    range(l + 1, 0, 3), nullptr, motionGroups(l + 2)});
                out.push_back({406, range(l + 1, 0, 3), range(l + 2, 0, 4),
                    nullptr, motionGroups(l + 3)});
                out.push_back({407, range(l + 2, 0, 4), range(l + 2, 4, 4),
                    nullptr, motionGroups(l + 3)});
                out.push_back({408, range(l + 2, 4, 4), range(l + 2, 0, 4),
                    nullptr, motionGroups(l + 3)});
                out.push_back({409, range(l + 2, 0, 4), range(l + 2, 4, 4),
                    nullptr, motionGroups(l + 3)});
                out.push_back({432, range(l + 2, 4, 4), range(l + 1, 0, 4),
                    nullptr, motionGroups(l + 2)});
                out.push_back({410, join(range(l + 1, 0, 4), {at(motion, l + 1)}),
                    {&motion[l]}, nullptr, motionGroups(l + 2)});

                if (l < R) {
                    out.push_back({411, join(ordered, {at(refined, l + 1)}),
                        range(l + 1, 0, 4), nullptr, motionGroups(l + 2)});
                    out.push_back({412, range(l + 1, 0, 4), range(l + 2, 0, 4),
                        nullptr, motionGroups(l + 3)});
                    out.push_back({413, range(l + 2, 0, 4), range(l + 2, 4, 4),
                        nullptr, motionGroups(l + 3)});
                    out.push_back({414, range(l + 2, 4, 4), range(l + 2, 0, 4),
                        nullptr, motionGroups(l + 3)});
                    out.push_back({432, range(l + 2, 0, 4), range(l + 1, 0, 4),
                        nullptr, motionGroups(l + 2)});
                    out.push_back({415, join(range(l + 1, 0, 4), {at(refined, l + 1)}),
                        {&refined[l]}, nullptr, motionGroups(l + 2)});
                }

                if (l < M) {
                    out.push_back({422, join(ordered, {&motion[l], at(refined, l)}),
                        range(l + 1, 0, 2), nullptr, motionGroups(l + 2)});
                    out.push_back({423, range(l + 1, 0, 2), range(l + 2, 0, 2),
                        nullptr, motionGroups(l + 3)});
                    out.push_back({424, range(l + 2, 0, 2), range(l + 2, 2, 2),
                        nullptr, motionGroups(l + 3)});
                    out.push_back({425, range(l + 2, 2, 2), range(l + 2, 0, 2),
                        nullptr, motionGroups(l + 3)});
                    // Lossless Scaling leaves this pass's second pair unbound.
                    out.push_back({432, join(range(l + 2, 0, 2), {&this->zero, &this->zero}),
                        join(range(l + 1, 0, 2), {sinkImage, sinkImage}),
                        nullptr, motionGroups(l + 2)});
                    out.push_back({426, join(range(l + 1, 0, 2),
                            {at(blend0, l + 1), at(blend1, l + 1)}),
                        {&blend0[l], &blend1[l]}, nullptr, motionGroups(l + 2)});
                }
                return out;
            };
            const auto forward = direction(true);
            const auto backward = direction(false);
            if (forward.size() != backward.size())
                throw ls::error("LSFG 4.0 motion directions differ in length");
            const bool overlapUi = i == 0 && L >= 2;
            for (size_t k = 0; k < forward.size(); ++k) {
                const bool withUi = overlapUi && k < uiPasses.size();
                passes.push_back(forward[k]);
                passes.back().batch = withUi ? 3 : 2;
                passes.push_back(backward[k]);
                if (withUi)
                    passes.push_back(uiPasses[k]);
            }
            if (i == 0 && !overlapUi)
                passes.insert(passes.end() - static_cast<std::ptrdiff_t>(2 * forward.size()),
                    uiPasses.begin(), uiPasses.end());
        }
        // Occlusion at a quarter of flow resolution.
        passes.push_back({403, {&this->refinedA[0], &this->refinedB[0],
            &this->blendA1[0], &this->blendB1[0]}, {&this->tail0, &this->tail1},
            nullptr, groups(ctx.sourceExtent, 64, 64)});

        // 404: synthesize each generated frame between the two frame copies.
        for (size_t i = 0; i < count; ++i)
            outputSpecs.at(p).push_back({404, {&this->frameCopies[q], &this->frameCopies[p],
                &this->motionA[0], &this->motionB[0], &this->refinedA[0], &this->refinedB[0],
                &this->blendA0[0], &this->blendB0[0], &this->blendA1[0], &this->blendB1[0],
                &this->tail0, &this->tail1, this->uiDetection ? &this->uiMask : &this->zero},
                {&destImages.at(i)}, &this->outputConstants[i],
                groups(ctx.sourceExtent, 16, 16)});
    }

    const auto& registry = ctx.shaders.get();
    const auto samplersOf = [](const uint32_t stage) {
        const auto specs = detail::lsfg40ShaderSpecs();
        const auto found = std::ranges::find(specs, stage, &detail::Lsfg40ShaderSpec::resourceId);
        if (found == specs.end())
            throw ls::error("unknown LSFG 4.0 stage " + std::to_string(stage));
        return found->contract.samplers;
    };
    vk::Limits limits{};
    for (const auto* specs : {&prepassSpecs, &outputSpecs})
        for (const auto& list : *specs)
            for (const auto& spec : list) {
                limits.sets += 1;
                limits.sampled_images += static_cast<uint32_t>(spec.sampled.size());
                limits.storage_images += static_cast<uint32_t>(spec.storage.size());
                limits.samplers += static_cast<uint32_t>(samplersOf(spec.stage));
                limits.uniform_buffers += spec.constants ? 1U : 0U;
            }
    this->pool.emplace(ctx.vk, limits);

    const auto build = [&](const PassSpec& spec) {
        ManagedShaderBuilder builder;
        for (const auto* image : spec.sampled)
            static_cast<void>(builder.sampled(*image));
        for (const auto* image : spec.storage)
            static_cast<void>(builder.storage(*image));
        // Register s0 is the border sampler and s1 the clamping sampler.
        static_cast<void>(builder.sampler(ctx.bnbSampler));
        if (samplersOf(spec.stage) > 1)
            static_cast<void>(builder.sampler(ctx.eabSampler));
        if (spec.constants)
            static_cast<void>(builder.buffer(*spec.constants));
        return Dispatch{builder.build(ctx.vk, *this->pool, registry.lsfg40(spec.stage)),
            spec.groups, spec.batch};
    };
    for (size_t p = 0; p < 2; ++p) {
        this->prepass.at(p).reserve(prepassSpecs.at(p).size());
        for (const auto& spec : prepassSpecs.at(p))
            this->prepass.at(p).push_back(build(spec));
        this->outputs.at(p).reserve(outputSpecs.at(p).size());
        for (const auto& spec : outputSpecs.at(p))
            this->outputs.at(p).push_back(build(spec));
    }
}

void Lsfg40Graph::initialize(const vk::Vulkan& vk, const vk::CommandBuffer& cmd) const {
    std::vector<VkImage> images;
    const auto add = [&images](const std::vector<vk::Image>& set) {
        for (const auto& image : set)
            images.push_back(image.handle());
    };
    add(this->frameCopies);
    add(this->pyramid);
    add(this->features);
    add(this->globalFeatures);
    for (const auto& level : this->scratch)
        add(level);
    for (const auto& level : this->scratchB)
        add(level);
    for (const auto& level : this->featureScratch)
        add(level);
    for (const auto* set : {&this->motionA, &this->motionB, &this->refinedA, &this->refinedB,
            &this->blendA0, &this->blendA1, &this->blendB0, &this->blendB1})
        add(*set);
    for (const auto* image : {&this->tail0, &this->tail1, &this->uiMask, &this->uiHistory,
            &this->zero, &this->sink, &this->sinkB})
        images.push_back(image->handle());

    std::vector<VkImageMemoryBarrier> barriers;
    barriers.reserve(images.size());
    for (const auto image : images)
        barriers.push_back({
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_GENERAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = image,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
        });
    vk.df().CmdPipelineBarrier(cmd.handle(),
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 0, nullptr, 0, nullptr, static_cast<uint32_t>(barriers.size()), barriers.data());
    const VkClearColorValue clear{};
    const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    for (const auto image : images)
        vk.df().CmdClearColorImage(cmd.handle(), image, VK_IMAGE_LAYOUT_GENERAL,
            &clear, 1, &range);
    for (auto& barrier : barriers) {
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
    }
    vk.df().CmdPipelineBarrier(cmd.handle(),
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        0, 0, nullptr, 0, nullptr, static_cast<uint32_t>(barriers.size()), barriers.data());
}

void Lsfg40Graph::recordPrepass(const vk::Vulkan& vk, const vk::CommandBuffer& cmd,
        const size_t fidx) const {
    const auto& passes = this->prepass.at(fidx % 2);
    std::vector<ManagedDispatch> batch;
    for (size_t i = 0; i < passes.size();) {
        const auto& pass = passes[i];
        if (pass.batch <= 1) {
            pass.shader.dispatch(vk, cmd, pass.groups);
            ++i;
            continue;
        }
        batch.clear();
        for (size_t k = 0; k < pass.batch; ++k)
            batch.push_back({std::cref(passes.at(i + k).shader), passes.at(i + k).groups});
        ManagedShader::dispatchIndependent(vk, cmd, batch);
        i += pass.batch;
    }
}

void Lsfg40Graph::recordOutput(const vk::Vulkan& vk, const vk::CommandBuffer& cmd,
        const size_t index, const size_t fidx) const {
    const auto& pass = this->outputs.at(fidx % 2).at(index);
    pass.shader.dispatch(vk, cmd, pass.groups);
}

void Lsfg40Graph::setTimestamp(const vk::Vulkan& vk, const size_t index, const float timestamp) {
    auto constants = this->defaults;
    constants.timestamp = timestamp;
    this->outputConstants.at(index).write(vk, constants);
}
