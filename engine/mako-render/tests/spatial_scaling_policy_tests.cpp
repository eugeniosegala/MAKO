/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "spatial_scaling_policy.hpp"
#include "shaders/spatial_scaling_spirv.hpp"
#include <span>
#include "swapchain/create_policy.hpp"

#include <bit>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>

using namespace mako::layer;

namespace {
    void expect(const bool condition, const char* message) {
        if (condition)
            return;
        std::cerr << message << '\n';
        std::exit(1);
    }

    VariablePresentationPixelBudgets uniformPresentationBudgets(
            const uint64_t pixels) {
        return {pixels, pixels, pixels};
    }

    VkSurfaceCapabilitiesKHR fixedCapabilities(
            const uint32_t width, const uint32_t height) {
        return {
            .currentExtent = {width, height},
            .minImageExtent = {16, 16},
            .maxImageExtent = {width, height},
            .maxImageArrayLayers = 4,
            .supportedCompositeAlpha =
                VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR |
                VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
            .supportedUsageFlags = VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        };
    }

    VkPhysicalDeviceMemoryProperties memoryProperties(
            const VkDeviceSize deviceLocalHeapBytes) {
        VkPhysicalDeviceMemoryProperties properties{};
        properties.memoryHeapCount = 1;
        properties.memoryHeaps[0] = {
            .size = deviceLocalHeapBytes,
            .flags = VK_MEMORY_HEAP_DEVICE_LOCAL_BIT,
        };
        return properties;
    }
}

namespace {
    void testVariableMemoryGraphAdmission() {
        constexpr VkDeviceSize mib = 1024 * 1024;
        constexpr VkDeviceSize gib = 1024 * mib;
        constexpr auto pre = SpatialFramePipelinePlacement::PreFrameGeneration;
        constexpr auto post = SpatialFramePipelinePlacement::PostFrameGeneration;
        const auto properties = memoryProperties(8 * gib);
        VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT,
        };
        budget.heapBudget[0] = gib;
        budget.heapUsage[0] = 312 * mib; // 200 MiB after the 512 MiB reserve.
        const auto memory = variablePresentationMemoryAdmission(properties, &budget);
        const auto preGraph = variablePresentationResourceAdmission(
            memory, {960, 540}, VK_FORMAT_B8G8R8A8_UNORM, 5, 2, pre
        );
        const auto postGraph = variablePresentationResourceAdmission(
            memory, {960, 540}, VK_FORMAT_B8G8R8A8_UNORM, 5, 2, post
        );
        const VariablePresentationPixelBudgets limits{
            preGraph.effectivePixelBudget, postGraph.effectivePixelBudget,
            memory.effectivePixelBudget,
        };
        expect(preGraph.fixedSourceBytes == 16 * mib + 960 * 540 * 24 &&
                preGraph.presentationBytesPerPixel == 100,
            "Pre-FG must price both transport sources and private FG at presentation resolution");
        expect(postGraph.fixedSourceBytes == 16 * mib + 960 * 540 * 96 &&
                postGraph.presentationBytesPerPixel == 28,
            "Post-FG must retain source-resolution FG and output-resolution WSI pricing");
        expect(limits.preFrameGeneration < 1920 * 1080 &&
                limits.postFrameGeneration > 1920 * 1080,
            "200 MiB cannot admit the pre-FG 1080p graph using the cheaper post-FG pixel limit");
        VkSurfaceCapabilitiesKHR caps{
            .currentExtent = {UINT32_MAX, UINT32_MAX},
            .minImageExtent = {16, 16},
            .maxImageExtent = {8192, 8192},
        };
        SpatialScalingPolicy policy{.enabled = true, .factor = 2.0F, .supersampling = true};
        const auto cold = scalingDecisionForCreate(
            policy, true, 1, caps, {960, 540}, std::nullopt, std::nullopt,
            limits, std::nullopt, false, memory.staticPixelBudget
        );
        expect(!cold.extents && cold.memoryAdmissionPlacement == pre && cold.inactiveReason ==
                SpatialScalingInactiveReason::VariableSurfaceMemoryBudget,
            "A cold pre-FG create must reject a graph that would consume the reserved headroom");
        const SpatialScalingExtents previous{{1280, 720}, {2560, 1440}};
        const auto downshift = scalingDecisionForCreate(
            policy, true, 2, caps, {960, 540}, previous, std::nullopt,
            limits, std::nullopt, false, memory.staticPixelBudget
        );
        expect(!downshift.extents && !downshift.reusedPreviousPresentationBudget,
            "A smaller source/output crossing from post-FG to pre-FG needs fresh admission");
        policy.factor = 1.5F;
        const auto rollback = scalingDecisionForCreate(
            policy, true, 3, caps, {1280, 720}, previous, std::nullopt,
            limits, std::nullopt, false, memory.staticPixelBudget, previous
        );
        expect(!rollback.extents && !rollback.reusedRollbackPresentationBudget,
            "Factor rollback proof cannot authorize a different frame-generation placement");

        // The old output-pixel allowance could exceed the source-growth
        // allowance several times over. Keep these quantities independent.
        const auto growthMemory = variablePresentationMemoryAdmission(properties, &budget);
        const auto growthGraph = variablePresentationResourceAdmission(
            growthMemory, {2560, 1440}, VK_FORMAT_B8G8R8A8_UNORM, 5, 2, post
        );
        const VariablePresentationPixelBudgets growthLimits{
            .preFrameGeneration = 8'000'000,
            .postFrameGeneration = 8'000'000,
            .sourceGrowth = growthMemory.effectivePixelBudget,
        };
        policy.factor = 2.0F;
        const auto growth = scalingDecisionForCreate(
            policy, true, 4, caps, {2560, 1440},
            SpatialScalingExtents{{1920, 1080}, {3840, 2160}}, std::nullopt,
            growthLimits, std::nullopt, false, memory.staticPixelBudget
        );
        expect(!growth.extents && growth.memoryAdmissionPlacement == post &&
                !growth.reusedPreviousSourceGrowthHeadroom &&
                growthGraph.effectivePixelBudget == 0,
            "Source growth must not spend an output-only pixel allowance as source memory");

        // Exercise device sizes and live pressure without pretending these
        // synthetic heaps measure a GPU's processing speed or memory layout.
        for (const auto heapGiB : {1, 2, 4, 8, 16, 24, 48}) {
            const auto device = memoryProperties(static_cast<VkDeviceSize>(heapGiB) * gib);
            budget.heapBudget[0] = device.memoryHeaps[0].size;
            for (const auto source : {VkExtent2D{640, 360}, VkExtent2D{960, 540},
                    VkExtent2D{1920, 1080}, VkExtent2D{2560, 1440}, VkExtent2D{3840, 2160}}) {
                for (const auto format : {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R16G16B16A16_SFLOAT}) {
                    for (const uint32_t imageCount : {3U, 5U, 7U}) {
                        for (const size_t capacity : {1U, 2U, 4U}) {
                            uint64_t previousPre = UINT64_MAX;
                            uint64_t previousPost = UINT64_MAX;
                            for (const auto usagePercent : {0, 25, 50, 75, 90, 100, 110}) {
                                budget.heapUsage[0] = budget.heapBudget[0] * usagePercent / 100;
                                const auto live = variablePresentationMemoryAdmission(device, &budget);
                                for (const auto placement : {pre, post}) {
                                    const auto graph = variablePresentationResourceAdmission(
                                        live, source, format, imageCount, capacity, placement
                                    );
                                    auto& preceding = placement == pre ? previousPre : previousPost;
                                    expect(graph.livePixelBudget && graph.effectivePixelBudget <= preceding &&
                                            graph.effectivePixelBudget <= live.staticPixelBudget,
                                        "Rising usage must never increase admission or exceed the static ceiling");
                                    preceding = graph.effectivePixelBudget;
                                    const auto available = budget.heapBudget[0] > budget.heapUsage[0]
                                        ? budget.heapBudget[0] - budget.heapUsage[0] : 0;
                                    const auto spendable = available > live.reservedHeadroomBytes
                                        ? available - live.reservedHeadroomBytes : 0;
                                    if (graph.effectivePixelBudget > 0) {
                                        expect(graph.fixedSourceBytes + graph.effectivePixelBudget *
                                                graph.presentationBytesPerPixel <= spendable,
                                            "Every admitted graph must fit without consuming the non-MAKO reserve");
                                    } else if (usagePercent >= 100) {
                                        expect(*graph.livePixelBudget == 0,
                                            "At or above budget, unsigned subtraction must not invent free memory");
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        // Equal factors on either side of the exact placement boundary
        // can have different costs; admission must use the matching graph.
        budget.heapBudget[0] = gib;
        budget.heapUsage[0] = 312 * mib;
        for (const auto source : {VkExtent2D{960, 600}, VkExtent2D{962, 600}}) {
            const auto edgePre = variablePresentationResourceAdmission(
                memory, source, VK_FORMAT_B8G8R8A8_UNORM, 5, 2, pre
            );
            const auto edgePost = variablePresentationResourceAdmission(
                memory, source, VK_FORMAT_B8G8R8A8_UNORM, 5, 2, post
            );
            const auto edge = scalingDecisionForCreate(
                policy, true, 5, caps, source, std::nullopt, std::nullopt,
                VariablePresentationPixelBudgets{
                    edgePre.effectivePixelBudget, edgePost.effectivePixelBudget,
                    memory.effectivePixelBudget,
                }, std::nullopt, false, memory.staticPixelBudget
            );
            expect(edge.extents.has_value() == (source.width == 962),
                "The exact 1920x1200 boundary must price pre-FG; the next larger output must price post-FG");
        }
        auto multipleHeaps = memoryProperties(16 * gib);
        multipleHeaps.memoryHeaps[0].flags = 0; // System RAM is not VRAM.
        multipleHeaps.memoryHeapCount = 3;
        multipleHeaps.memoryHeaps[1] = {2 * gib, VK_MEMORY_HEAP_DEVICE_LOCAL_BIT};
        multipleHeaps.memoryHeaps[2] = {8 * gib, VK_MEMORY_HEAP_DEVICE_LOCAL_BIT};
        budget.heapBudget[0] = 16 * gib;
        budget.heapBudget[1] = gib;
        budget.heapBudget[2] = 7 * gib;
        budget.heapUsage[2] = 6 * gib;
        const auto selectedHeap = variablePresentationMemoryAdmission(multipleHeaps, &budget);
        expect(selectedHeap.heapBytes == 8 * gib && selectedHeap.heapBudgetBytes == 7 * gib &&
                selectedHeap.heapUsageBytes == 6 * gib &&
                selectedHeap.effectivePixelBudget < selectedHeap.staticPixelBudget,
            "Static size and live usage must come from the same local heap, never aggregate unrelated RAM");
        const auto maximal = variablePresentationResourceAdmission(
            memory, {UINT32_MAX, UINT32_MAX}, VK_FORMAT_R16G16B16A16_SFLOAT,
            UINT32_MAX, std::numeric_limits<size_t>::max(), post
        );
        expect(maximal.effectivePixelBudget == 0 && maximal.fixedSourceBytes == UINT64_MAX,
            "Pathological sizes and capacities must saturate and reject, never wrap into cheap allocations");
        const auto fourOutputs = variablePresentationResourceAdmission(
            memory, {960, 540}, VK_FORMAT_B8G8R8A8_UNORM, 7, 4, pre
        );
        expect(fourOutputs.presentationBytesPerPixel == 132,
            "5x must reserve its larger full-Flow Quality backend as well as four transport outputs");
    }
}

int main() {
    {
        ls::GameConf profile{};
        profile.scaling_enabled = false;
        const VkExtent2D source{2560, 1440};
        const VkExtent2D display{3840, 2160};
        for (bool internalResize : {false, true}) {
            for (bool admitted : {false, true}) {
                expect(bridgeDisplayResizeSharpenSourceRequired(internalResize, admitted,
                        source, display) == (internalResize && admitted),
                    "Shader source footprint requires an admitted internal display resize");
            }
        }
        for (const auto target : {source, VkExtent2D{1920,1080},
                VkExtent2D{3840,2400}, VkExtent2D{7680,4320}}) {
            expect(!bridgeDisplayResizeSharpenSourceRequired(true, true, source, target),
                "Native replacement and incompatible geometry must retain original shader sampling");
        }
        expect(!bridgeDisplayResizeSharpenSourceRequired(true, true, {0,0}, display),
            "Unknown source geometry must not reach the shader handoff");
        expect(bridgeDisplayResizeSharpenSourceRequired(true, true, {1920,1080}, display),
            "The maximum admitted 2x internal resize must retain source-pixel sharpening");
        for (unsigned gates = 0; gates < 8; ++gates) {
            const auto resize = bridgeDisplayResizePolicy(profile,
                (gates & 1) != 0, (gates & 2) != 0, (gates & 4) != 0,
                source, display);
            expect(resize.has_value() == (gates == 7),
                "Display resize requires the private bridge, HDR opt-in and FG provisioning");
        }
        // The game's current colour mode is not an input: SDR content on the
        // HDR-capable bridge must reach Gamescope at the display size too, or
        // Gamescope rescales every refresh and bridge frames miss refreshes.
        const auto resize = bridgeDisplayResizePolicy(
            profile, true, true, true, source, display);
        expect(resize && resize->enabled && !resize->supersampling &&
                resize->preserveFrameGenerationSource && !profile.scaling_enabled,
            "Bridge display resize must preserve the saved Scaling choice and cap output at the display");
        profile.scaling_enabled = true;
        expect(!bridgeDisplayResizePolicy(
                profile, true, true, true, source, display),
            "Explicit user scaling must retain its own geometry and method");
        profile.scaling_enabled = false;
        for (const VkExtent2D target : {source, VkExtent2D{1920, 1080},
                VkExtent2D{3840, 2400}, VkExtent2D{7680, 4320}, VkExtent2D{0, 0}}) {
            expect(!bridgeDisplayResizePolicy(
                    profile, true, true, true, source, target),
                "Bridge display resize must reject no-op, downscale, aspect mismatch and oversized targets");
        }
        expect(!bridgeDisplayResizePolicy(profile, true, true, true,
                source, std::nullopt) &&
            !bridgeDisplayResizePolicy(profile, true, true, true,
                {0, 0}, display),
            "Unknown geometry must keep ordinary presentation");
        auto caps = fixedCapabilities(8192, 8192);
        caps.currentExtent = {UINT32_MAX, UINT32_MAX};
        const auto accepted = scalingDecisionForCreate(*resize, true, 1,
            caps, source, std::nullopt, std::nullopt,
            uniformPresentationBudgets(10'000'000), display, true);
        expect(accepted.extents && sameExtent(accepted.extents->source, source) &&
                sameExtent(accepted.extents->presentation, display),
            "Bridge display resize must preserve the 1440p game source and select exact 4K output");
        const auto denied = scalingDecisionForCreate(*resize, true, 1,
            caps, source, std::nullopt, std::nullopt,
            uniformPresentationBudgets(0), display, true);
        expect(!denied.extents,
            "Bridge display resize must obey the existing memory-admission guard");

        const auto proven = committedVariableSurfaceScalingExtents(
            std::nullopt, true, true, true, false, false, source, display);
        auto nativeHop = committedVariableSurfaceScalingExtents(
            proven, true, true, false, false, false, display, display, true);
        // Borderless/fullscreen transitions can create more than one native
        // swapchain before returning to the game's original render size.
        nativeHop = committedVariableSurfaceScalingExtents(
            nativeHop, true, true, false, false, false, display, display, true);
        expect(nativeHop && sameExtent(nativeHop->source, source) &&
                sameExtent(nativeHop->presentation, display),
            "Native display-sized HDR window-mode hops must retain the original split proof");
        const auto restored = scalingDecisionForCreate(*resize, true, 1,
            caps, source, nativeHop, std::nullopt,
            uniformPresentationBudgets(0), display, true, 10'000'000);
        expect(restored.extents && restored.reusedPreviousPresentationBudget &&
                sameExtent(restored.extents->source, source) &&
                sameExtent(restored.extents->presentation, display),
            "Returning from native 4K to 1440p must recover proven 4K output despite delayed live budget accounting");
        expect(!committedVariableSurfaceScalingExtents(
                proven, true, true, false, false, false, display, display),
            "Other presentation paths must keep clearing proof on native source changes");
        expect(!committedVariableSurfaceScalingExtents(
                std::nullopt, true, true, false, false, false, display, display, true),
            "A native-only launch cannot invent a previous display resize allocation");
        expect(!committedVariableSurfaceScalingExtents(
                SpatialScalingExtents{display, display}, true, true, false,
                false, false, display, display, true),
            "A native-only allocation cannot become split-extent proof");
        for (const VkExtent2D changed : {VkExtent2D{1920, 1080},
                VkExtent2D{4096, 2160}, VkExtent2D{7680, 4320}}) {
            expect(!committedVariableSurfaceScalingExtents(
                    proven, true, true, false, false, false, changed, changed, true),
                "Unrelated window/display extents must discard the old HDR allocation proof");
        }
        expect(!committedVariableSurfaceScalingExtents(
                proven, false, true, false, false, false, display, display, true) &&
            !committedVariableSurfaceScalingExtents(
                proven, true, false, false, false, false, display, display, true),
            "Inactive profiles and fixed surfaces cannot retain HDR bridge proof");
        const VkExtent2D largerSource{2880, 1620};
        const auto sourceGrowth = scalingDecisionForCreate(*resize, true, 1,
            caps, largerSource, nativeHop, std::nullopt,
            uniformPresentationBudgets(0), display, true, 10'000'000);
        expect(!sourceGrowth.extents && !sourceGrowth.reusedPreviousPresentationBudget,
            "Retained HDR output proof cannot fund source growth without live headroom");
        expect(spatialScalingAdmissionRetryEligible(
                SpatialScalingInactiveReason::VariableSurfaceMemoryBudget,
                proven, largerSource, 2.0F, display, true),
            "Display-clamped HDR source growth must permit the bounded admission retry");
        expect(!spatialScalingAdmissionRetryEligible(
                SpatialScalingInactiveReason::VariableSurfaceMemoryBudget,
                proven, largerSource, 2.0F, VkExtent2D{7680, 4320}, true),
            "An admission retry cannot expand beyond the proven output envelope");

        // Small display targets also interpolate at source resolution.
        // Their admission must price the same graph that construction uses.
        const VkExtent2D smallSource{640, 360};
        const VkExtent2D smallDisplay{1280, 720};
        const auto smallPolicy = bridgeDisplayResizePolicy(
            profile, true, true, true, smallSource, smallDisplay);
        const VariablePresentationPixelBudgets postOnlyBudget{0, 1'000'000, 0};
        const auto small = scalingDecisionForCreate(*smallPolicy, true, 1,
            caps, smallSource, std::nullopt, std::nullopt,
            postOnlyBudget, smallDisplay, true);
        expect(small.extents && sameExtent(small.extents->presentation, smallDisplay) &&
                small.memoryAdmissionPlacement == SpatialFramePipelinePlacement::PostFrameGeneration,
            "Small display resize must use the source-resolution FG memory estimate");
        auto ordinary = *smallPolicy;
        ordinary.preserveFrameGenerationSource = false;
        const auto ordinaryDenied = scalingDecisionForCreate(ordinary, true, 1,
            caps, smallSource, std::nullopt, std::nullopt,
            postOnlyBudget, smallDisplay, true);
        expect(!ordinaryDenied.extents,
            "Ordinary low-resolution scaling must not borrow the cheaper post-FG budget");

        // The extent lifecycle is shared by explicit SDR/HDR scaling and
        // automatic bridge display resizing, independently of FG execution.
        for (const bool hdrAllowed : {false, true}) {
            for (const bool fg : {false, true}) {
                profile.scaling_enabled = true;
                profile.frame_generation_enabled = fg;
                profile.scaling_factor = 1.5F;
                const auto scaled = scalingDecisionForCreate(profile, true, 1,
                    caps, source, std::nullopt, std::nullopt,
                    uniformPresentationBudgets(10'000'000), display, true);
                expect(scaled.extents && sameExtent(scaled.extents->presentation, display),
                    "Explicit scaling must retain its requested output with or without FG");
                const auto retained = committedVariableSurfaceScalingExtents(
                    scaled.extents, true, true, false, false, false, display, display, true);
                const auto returned = scalingDecisionForCreate(profile, true, 1,
                    caps, source, retained, std::nullopt,
                    uniformPresentationBudgets(0), display, true, 10'000'000);
                expect(returned.extents && sameExtent(returned.extents->presentation, display),
                    "Explicit scaling must reuse its output after a native window-mode hop");
                expect(!bridgeDisplayResizePolicy(profile, true, hdrAllowed, fg, source, display),
                    "Automatic display geometry cannot replace explicit user scaling");
            }
        }
    }
    expect(spatialScalingProcessSupported(true, true, false, true),
        "explicit HDR colour on the isolated bridge must permit scaling");
    const auto declaresHalf = [](const std::span<const uint32_t> words) {
        for (size_t i = 5; i < words.size();) {
            const auto count = words[i] >> 16;
            expect(count && i + count <= words.size(), "embedded scaling SPIR-V must be well formed");
            if ((words[i] & 0xffffU) == 22U && count == 3U && words[i + 2] == 16U)
                return true;
            i += count;
        }
        return false;
    };
    expect(!declaresHalf(embedded::spatialScalingRgba8Spirv) &&
            !declaresHalf(embedded::spatialScalingRgba16fSpirv),
        "FP32 scaling variants must not require FP16 arithmetic");
    expect(declaresHalf(embedded::spatialScalingRgba8Fp16Spirv) &&
            declaresHalf(embedded::spatialScalingRgba16fFp16Spirv),
        "both FP16 scaling storage variants must contain real half arithmetic");

    testVariableMemoryGraphAdmission();
    expect(spatialScalingProcessSupported(false, false, false),
        "An ordinary desktop process must permit spatial scaling");
    expect(!spatialScalingProcessSupported(true, false, false),
        "A Gamescope environment hint must fail closed before X11 feedback");
    expect(!spatialScalingProcessSupported(false, true, false),
        "Confirmed Gamescope must fail closed while HDR exposure is allowed");
    expect(spatialScalingProcessSupported(true, false, true) &&
            spatialScalingProcessSupported(false, true, true),
        "Disabled HDR exposure must permit Gamescope scaling from either identity source");
    expect(liveGamescopeHdrReclassificationAllowed(false),
        "Unscaled swapchains must retain live Gamescope HDR transitions");
    expect(!liveGamescopeHdrReclassificationAllowed(true),
        "Scaled swapchains must remain on their immutable SDR boundary");

    expect(spatialSplitSurfaceScalingSupported(
            false, SpatialSurfaceOrigin::Unknown
        ) && spatialSplitSurfaceScalingSupported(
            false, SpatialSurfaceOrigin::Xlib
        ),
        "The direct combined Renderer must accept its application-owned surface");
    expect(spatialSplitSurfaceScalingSupported(
            true, SpatialSurfaceOrigin::Wayland
        ),
        "The lower split role must accept a Gamescope WSI Wayland surface");
    expect(!spatialSplitSurfaceScalingSupported(
            true, SpatialSurfaceOrigin::Unknown
        ) && !spatialSplitSurfaceScalingSupported(
            true, SpatialSurfaceOrigin::Xcb
        ) && !spatialSplitSurfaceScalingSupported(
            true, SpatialSurfaceOrigin::Xlib
        ),
        "The lower split role must fail legacy or unproven surfaces native");
    expect(std::string_view(spatialSurfaceOriginName(
            SpatialSurfaceOrigin::Wayland
        )) == "wayland" && std::string_view(spatialSurfaceOriginName(
            SpatialSurfaceOrigin::Xlib
        )) == "xlib",
        "Surface provenance diagnostics must remain machine-readable");

    const auto deckPlacement = selectSpatialFramePipelinePlacement(
        {852, 532}, {1280, 800}
    );
    expect(deckPlacement ==
            SpatialFramePipelinePlacement::PreFrameGeneration &&
            sameExtent(frameGenerationExtent(
                deckPlacement, {852, 532}, {1280, 800}
            ), {1280, 800}),
        "Deck-class outputs must reconstruct once before frame generation");
    const auto fullHdPlacement = selectSpatialFramePipelinePlacement(
        {1280, 720}, {1920, 1080}
    );
    expect(fullHdPlacement ==
            SpatialFramePipelinePlacement::PreFrameGeneration,
        "720p-to-1080p must retain the low-resolution pre-FG path");
    expect(selectSpatialFramePipelinePlacement(
            {1280, 800}, {1920, 1200}
        ) == SpatialFramePipelinePlacement::PreFrameGeneration,
        "The 1920x1200 low-resolution budget boundary must remain pre-FG");
    expect(selectSpatialFramePipelinePlacement(
            {1720, 600}, {2560, 900}
        ) == SpatialFramePipelinePlacement::PreFrameGeneration,
        "An ultrawide output at the same 1920x1200 pixel budget must remain pre-FG");
    expect(selectSpatialFramePipelinePlacement(
            {1720, 600}, {2562, 900}
        ) == SpatialFramePipelinePlacement::PostFrameGeneration,
        "An ultrawide output above the presentation pixel budget must use post-FG");
    const auto fourKPlacement = selectSpatialFramePipelinePlacement(
        {1920, 1080}, {3840, 2160}
    );
    expect(fourKPlacement ==
            SpatialFramePipelinePlacement::PostFrameGeneration &&
            sameExtent(frameGenerationExtent(
                fourKPlacement, {1920, 1080}, {3840, 2160}
            ), {1920, 1080}),
        "1080p-to-4K must keep interpolation resources at source resolution");
    expect(spatialScalerTransitionRequiresGeneratedRenderDrain(
            fourKPlacement) &&
            !spatialScalerTransitionRequiresGeneratedRenderDrain(
                SpatialFramePipelinePlacement::PreFrameGeneration),
        "Only post-FG live scaler replacement must drain generated render work");
    expect(selectSpatialFramePipelinePlacement(
            {2560, 1440}, {3840, 2160}
        ) == SpatialFramePipelinePlacement::PostFrameGeneration,
        "1440p-to-4K must keep the high-resolution source-FG path");
    expect(std::string_view(spatialFramePipelinePlacementName(
            fourKPlacement)) == "post-frame-generation" &&
            std::string_view(spatialFramePipelinePlacementReason(
                fourKPlacement)) ==
                "source-resolution-frame-generation-saves-high-resolution-work",
        "Pipeline placement diagnostics must remain stable and machine-readable");
    expect(selectSpatialFramePipelinePlacement(
            {0, 0}, {3840, 2160}
        ) == SpatialFramePipelinePlacement::PreFrameGeneration,
        "Invalid extents must fail to the conservative pre-FG placement");
    const auto directSourceUsage = frameGenerationSourceImageUsage(
        SpatialFramePipelinePlacement::PreFrameGeneration, true
    );
    expect((directSourceUsage & VK_IMAGE_USAGE_STORAGE_BIT) != 0 &&
            (directSourceUsage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0 &&
            (directSourceUsage & VK_IMAGE_USAGE_TRANSFER_DST_BIT) != 0 &&
            (directSourceUsage & VK_IMAGE_USAGE_SAMPLED_BIT) != 0,
        "Pre-FG scaling sources must support direct compute reconstruction and backend sampling");
    expect((frameGenerationSourceImageUsage(
                SpatialFramePipelinePlacement::PostFrameGeneration, true
            ) & VK_IMAGE_USAGE_STORAGE_BIT) == 0 &&
            (frameGenerationSourceImageUsage(
                SpatialFramePipelinePlacement::PreFrameGeneration, false
            ) & VK_IMAGE_USAGE_STORAGE_BIT) == 0,
        "Post-FG and FG-only sources must retain the narrow transport usage contract");
    expect(directSpatialFrameGenerationOutputEligible(
            SpatialFramePipelinePlacement::PreFrameGeneration, true, 2
        ) && !directSpatialFrameGenerationOutputEligible(
            SpatialFramePipelinePlacement::PostFrameGeneration, true, 2
        ) && !directSpatialFrameGenerationOutputEligible(
            SpatialFramePipelinePlacement::PreFrameGeneration, false, 2
        ) && !directSpatialFrameGenerationOutputEligible(
            SpatialFramePipelinePlacement::PreFrameGeneration, true, 1
        ),
        "Direct spatial output eligibility must remain limited to the complete pre-FG source pair");

    VkSurfaceCapabilitiesKHR surfaceCapabilities{
        .supportedCompositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .supportedUsageFlags = VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
            VK_IMAGE_USAGE_TRANSFER_DST_BIT,
    };
    expect(spatialScalingSurfaceCapabilitiesSupported(surfaceCapabilities),
        "An opaque transfer-capable surface must pass scaling preflight");
    surfaceCapabilities.supportedCompositeAlpha =
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR;
    expect(!spatialScalingSurfaceCapabilitiesSupported(surfaceCapabilities),
        "A surface without opaque composition must fail scaling preflight");
    surfaceCapabilities.supportedCompositeAlpha =
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    surfaceCapabilities.supportedUsageFlags = VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    expect(!spatialScalingSurfaceCapabilitiesSupported(surfaceCapabilities),
        "A surface without bidirectional transfer usage must fail scaling preflight");

    expect(spatialScalingFixedSurfacePreflightSupported(true, 4, 2),
        "A fixed Gamescope surface with compatible SDR and unrelated HDR formats must remain scalable");
    expect(!spatialScalingFixedSurfacePreflightSupported(true, 4, 0),
        "A fixed surface without any compatible advertised format must fail closed");
    expect(!spatialScalingFixedSurfacePreflightSupported(false, 4, 4),
        "Compatible formats must not bypass the presentation-queue requirement");
    expect(!spatialScalingFixedSurfacePreflightSupported(true, 0, 0),
        "An empty surface-format enumeration must fail closed");

    const VkSwapchainCreateInfoKHR ordinarySwapchain{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .flags = 0,
        .imageArrayLayers = 1,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = VK_PRESENT_MODE_FIFO_KHR,
    };
    expect(spatialScalingSwapchainShapeSupported(ordinarySwapchain),
        "An opaque single-layer ordinary FIFO swapchain must support scaling");

    auto layeredSwapchain = ordinarySwapchain;
    layeredSwapchain.imageArrayLayers = 2;
    expect(!spatialScalingSwapchainShapeSupported(layeredSwapchain),
        "Array-layer swapchains must fail the initial scaling shape contract");

    auto protectedSwapchain = ordinarySwapchain;
    protectedSwapchain.flags = VK_SWAPCHAIN_CREATE_PROTECTED_BIT_KHR;
    expect(!spatialScalingSwapchainShapeSupported(protectedSwapchain),
        "Protected swapchains must fail the initial scaling shape contract");

    auto splitInstanceSwapchain = ordinarySwapchain;
    splitInstanceSwapchain.flags =
        VK_SWAPCHAIN_CREATE_SPLIT_INSTANCE_BIND_REGIONS_BIT_KHR;
    expect(!spatialScalingSwapchainShapeSupported(splitInstanceSwapchain),
        "Split-instance device-group swapchains must fail the initial scaling shape contract");

    auto sharedDemandSwapchain = ordinarySwapchain;
    sharedDemandSwapchain.presentMode =
        VK_PRESENT_MODE_SHARED_DEMAND_REFRESH_KHR;
    expect(!spatialScalingSwapchainShapeSupported(sharedDemandSwapchain),
        "Shared-demand swapchains must fail the scaling shape contract");

    auto sharedContinuousSwapchain = ordinarySwapchain;
    sharedContinuousSwapchain.presentMode =
        VK_PRESENT_MODE_SHARED_CONTINUOUS_REFRESH_KHR;
    expect(!spatialScalingSwapchainShapeSupported(sharedContinuousSwapchain),
        "Shared-continuous swapchains must fail the scaling shape contract");

    auto nonOpaqueSwapchain = ordinarySwapchain;
    nonOpaqueSwapchain.compositeAlpha =
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR;
    expect(!spatialScalingSwapchainShapeSupported(nonOpaqueSwapchain),
        "Non-opaque swapchains must fail the initial scaling shape contract");

    ls::GameConf profile{
        .scaling_enabled = true,
        .scaling_method = ls::ScalingMethod::Mako,
        .scaling_factor = 1.5F,
    };

    auto deckCapabilities = fixedCapabilities(1280, 800);
    const auto deck = virtualizeSurfaceCapabilities(
        profile, deckCapabilities
    );
    expect(deck.has_value(), "A fixed Deck output must support scaling");
    expect(deck->source.width == 852 && deck->source.height == 532,
        "The Deck source extent must be deterministically rounded down to even pixels");
    expect(deck->presentation.width == 1280 &&
            deck->presentation.height == 800,
        "The native presentation extent must be preserved");
    expect(sameExtent(deckCapabilities.currentExtent, deck->source),
        "The application must observe the scaled source extent");
    expect(deckCapabilities.minImageExtent.width <= deck->source.width &&
            deckCapabilities.maxImageExtent.width >= deck->source.width,
        "Virtual capabilities must retain a self-consistent extent range");
    expect(deckCapabilities.maxImageArrayLayers == 1 &&
            deckCapabilities.supportedCompositeAlpha ==
                VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        "Virtual capabilities must advertise only the accepted swapchain shape");

    profile.frame_generation_enabled = false;
    const auto scalingOnly = selectSpatialScalingExtents(
        profile, fixedCapabilities(1280, 800)
    );
    expect(scalingOnly && sameExtent(scalingOnly->source, deck->source),
        "Scaling-only mode must not depend on frame-generation enablement");
    profile.frame_generation_enabled = true;
    profile.adaptive = true;
    const auto combinedAdaptive = selectSpatialScalingExtents(
        profile, fixedCapabilities(1280, 800)
    );
    expect(combinedAdaptive &&
            sameExtent(combinedAdaptive->source, deck->source),
        "Adaptive frame generation must not alter spatial extent selection");
    profile.adaptive = false;

    profile.scaling_method = ls::ScalingMethod::Native;
    const auto nativeBaseline = selectSpatialScalingExtents(
        profile, fixedCapabilities(1280, 800)
    );
    expect(ls::spatialScalingRequested(profile) && nativeBaseline &&
            sameExtent(nativeBaseline->source, deck->source),
        "Native Resolution must retain the model-free reconstruction lane for live switching");
    profile.scaling_method = ls::ScalingMethod::Mako;

    profile.scaling_factor = 2.0F;
    const auto odd = selectSpatialScalingExtents(
        profile, fixedCapabilities(321, 181)
    );
    expect(odd && odd->source.width == 160 && odd->source.height == 90,
        "Odd presentation extents must round down safely at 2x");

    auto variable = fixedCapabilities(UINT32_MAX, UINT32_MAX);
    expect(!virtualizeSurfaceCapabilities(profile, variable),
        "Variable desktop surfaces must fail closed");
    expect(variable.currentExtent.width == UINT32_MAX &&
            variable.currentExtent.height == UINT32_MAX,
        "A failed policy must not mutate surface capabilities");

    profile.scaling_enabled = false;
    expect(!selectSpatialScalingExtents(
            profile, fixedCapabilities(1920, 1080)),
        "Disabled scaling must be a zero-work policy");

    profile.scaling_enabled = true;
    profile.scaling_factor = 1.0F;
    expect(!selectSpatialScalingExtents(
            profile, fixedCapabilities(1920, 1080)),
        "A 1x factor must bypass spatial scaling");

    profile.scaling_factor = 1.5F;
    const auto real = fixedCapabilities(1920, 1080);
    const FixedSurfaceScalingContract fixedContract{
        .extents = {
            .source = {1280, 720},
            .presentation = {1920, 1080},
        },
        .factor = 1.5F,
        .policyRevision = 7,
        .queryGeneration = 11,
    };
    FixedSurfaceCapabilityRelaySlot capabilityRelay;
    const auto lowerPhysicalDevice = reinterpret_cast<VkPhysicalDevice>(0x1);
    const auto otherPhysicalDevice = reinterpret_cast<VkPhysicalDevice>(0x2);
    const auto lowerSurface = std::bit_cast<VkSurfaceKHR>(uint64_t{0x10});
    const auto aliasedUpperSurface = std::bit_cast<VkSurfaceKHR>(uint64_t{0x20});
    static_cast<void>(aliasedUpperSurface);
    FixedSurfaceCapabilityRelaySlot createRelay;
    createRelay.begin(lowerPhysicalDevice);
    expect(!createRelay.scalingColorAllowed(lowerPhysicalDevice) &&
            createRelay.scalingColorAllowed(otherPhysicalDevice),
        "Gamescope colour normalization must preserve the application's veto on the creating device");
    createRelay.publish(lowerPhysicalDevice, lowerSurface, fixedContract);
    static_cast<void>(createRelay.consume(lowerPhysicalDevice));
    expect(createRelay.scalingColorAllowed(lowerPhysicalDevice),
        "Finishing a create must clear its colour veto before a later swapchain");
    createRelay.begin(lowerPhysicalDevice);
    createRelay.begin();
    expect(createRelay.scalingColorAllowed(lowerPhysicalDevice),
        "Resetting an abandoned create must also clear its colour veto");
    capabilityRelay.begin();
    capabilityRelay.publish(
        lowerPhysicalDevice, lowerSurface, fixedContract
    );
    const auto relayedAcrossAliasedSurface = capabilityRelay.consume(
        lowerPhysicalDevice
    );
    expect(relayedAcrossAliasedSurface &&
            lowerSurface != aliasedUpperSurface &&
            relayedAcrossAliasedSurface->lowerSurface == lowerSurface &&
            relayedAcrossAliasedSurface->contract.queryGeneration == 11,
        "A bracketed capability relay must preserve the lower contract when Gamescope aliases the upper surface handle");
    expect(!capabilityRelay.consume(lowerPhysicalDevice),
        "A capability relay contract must be consumable exactly once");
    capabilityRelay.publish(
        lowerPhysicalDevice, lowerSurface, fixedContract
    );
    expect(!capabilityRelay.consume(otherPhysicalDevice) &&
            !capabilityRelay.consume(lowerPhysicalDevice),
        "A physical-device mismatch must fail closed and clear the capability relay");
    capabilityRelay.publish(
        lowerPhysicalDevice, lowerSurface, fixedContract
    );
    capabilityRelay.begin();
    expect(!capabilityRelay.consume(lowerPhysicalDevice),
        "Beginning a capability query must clear any stale relay contract");
    expect(classifySpatialCreateRelay(
            fixedContract, fixedContract.extents.source
        ) == SpatialCreateRelayDecision::Split,
        "A fixed-surface create relay must accept the lower DSO's nonzero query generation");
    const FixedSurfaceScalingContract nativeCreateDecision{
        .extents = {
            .source = fixedContract.extents.presentation,
            .presentation = fixedContract.extents.presentation,
        },
        .factor = 1.5F,
        .policyRevision = 8,
        .queryGeneration = 12,
        .variableSurface = true,
        .inactiveReason = SpatialScalingInactiveReason::
            GamescopePresentationTargetNoHeadroom,
    };
    expect(classifySpatialCreateRelay(
            nativeCreateDecision, nativeCreateDecision.extents.source
        ) == SpatialCreateRelayDecision::Native,
        "An application native-extent override must remain a valid explicit lower create decision");
    capabilityRelay.publish(
        lowerPhysicalDevice, lowerSurface, nativeCreateDecision
    );
    const auto relayedNativeDecision = capabilityRelay.consume(
        lowerPhysicalDevice
    );
    expect(relayedNativeDecision &&
            relayedNativeDecision->contract.variableSurface &&
            relayedNativeDecision->contract.inactiveReason ==
                SpatialScalingInactiveReason::
                    GamescopePresentationTargetNoHeadroom,
        "A native lower create relay must preserve its variable-surface class and exact inactive reason");
    const FixedSurfaceScalingContract memoryConstrainedRelayContract{
        .extents = {
            .source = {2560, 1440},
            .presentation = {3840, 2160},
        },
        .factor = 2.0F,
        .spatialSurfaceScalingSupported = true,
        .variableSurface = true,
        .memoryBudgetConstrained = true,
    };
    const auto relayMetadata = fixedSurfaceScalingContractRelayMetadata(
        memoryConstrainedRelayContract
    );
    FixedSurfaceScalingContract roundTrippedRelayContract;
    expect(applyFixedSurfaceScalingContractRelayMetadata(
                roundTrippedRelayContract, relayMetadata
            ) &&
            roundTrippedRelayContract.spatialSurfaceScalingSupported &&
            roundTrippedRelayContract.variableSurface &&
            roundTrippedRelayContract.memoryBudgetConstrained &&
            roundTrippedRelayContract.inactiveReason ==
                SpatialScalingInactiveReason::None,
        "The cross-DSO create relay must preserve variable-surface memory-constraint metadata");
    auto invalidRelayMetadata = relayMetadata;
    invalidRelayMetadata.inactiveReason = UINT32_MAX;
    expect(!applyFixedSurfaceScalingContractRelayMetadata(
                roundTrippedRelayContract, invalidRelayMetadata
            ),
        "The cross-DSO create relay must reject an unknown inactive reason");
    const FixedSurfaceScalingContract liveFactorCreateDecision{
        .extents = {
            .source = {1706, 960},
            .presentation = {2560, 1440},
        },
        .factor = 1.5F,
        .policyRevision = 21,
        .queryGeneration = 19,
    };
    expect(classifySpatialCreateRelay(
            liveFactorCreateDecision, {1706, 960}
        ) == SpatialCreateRelayDecision::Split,
        "A guarded live-factor replacement must accept the exact lower fixed-surface decision");
    expect(classifySpatialCreateRelay(
            liveFactorCreateDecision, {1422, 800}
        ) == SpatialCreateRelayDecision::Unavailable,
        "A stale or mismatched lower create decision must still fail closed");
    expect(awaitLowerSpatialCreateRelay(true, true, false, false, true),
        "An upper fixed-surface create without a capability contract must reach the lower one-shot decision");
    expect(!awaitLowerSpatialCreateRelay(true, true, true, false, true) &&
            !awaitLowerSpatialCreateRelay(true, true, false, true, true) &&
            !awaitLowerSpatialCreateRelay(true, false, false, false, true) &&
            !awaitLowerSpatialCreateRelay(true, true, false, false, false),
        "Only the upper owner's unresolved fixed-surface create may await the lower relay");
    auto relayedSourceCapabilities = real;
    relayedSourceCapabilities.currentExtent = fixedContract.extents.source;
    expect(prepareFixedSurfaceCapabilityRelay(
            relayedSourceCapabilities, fixedContract
        ) && sameExtent(
            relayedSourceCapabilities.currentExtent,
            fixedContract.extents.presentation
        ),
        "a split relay must restore an already-virtualized capability only "
        "for its upper policy calculation");
    auto restoredNativeCapabilities = real;
    expect(prepareFixedSurfaceCapabilityRelay(
            restoredNativeCapabilities, fixedContract
        ) && sameExtent(
            restoredNativeCapabilities.currentExtent,
            fixedContract.extents.presentation
        ),
        "a split relay must preserve a WSI-restored native capability");
    auto unrelatedRelayCapabilities = real;
    unrelatedRelayCapabilities.currentExtent = {1600, 900};
    expect(!prepareFixedSurfaceCapabilityRelay(
            unrelatedRelayCapabilities, fixedContract
        ),
        "a split relay must fail closed for an extent outside the lower contract");
    const auto matchingFixed = scalingDecisionForCreate(
        profile, true, 7, real, {1280, 720}, std::nullopt, fixedContract
    );
    expect(matchingFixed.extents.has_value() &&
            matchingFixed.fixedContract &&
            matchingFixed.fixedContract->queryGeneration == 11 &&
            matchingFixed.inactiveReason ==
                SpatialScalingInactiveReason::None,
        "A create request matching the advertised source extent must scale");
    const auto nativeOverride = scalingDecisionForCreate(
        profile, true, 7, real, {1920, 1080}, std::nullopt, fixedContract
    );
    expect(!nativeOverride.extents &&
            nativeOverride.inactiveReason ==
                SpatialScalingInactiveReason::ApplicationExtentOverrideNoSplit,
        "A native application extent override must remain application-owned");
    const auto customOverride = scalingDecisionForCreate(
        profile, true, 7, real, {1600, 900}, std::nullopt, fixedContract
    );
    expect(!customOverride.extents &&
            customOverride.inactiveReason ==
                SpatialScalingInactiveReason::ApplicationExtentMismatch,
        "An application extent override must remain application-owned");
    const FixedSurfaceScalingContract changedFactorContract{
        .extents = {
            .source = {1536, 864},
            .presentation = {1920, 1080},
        },
        .factor = 1.25F,
        .policyRevision = 8,
        .queryGeneration = 12,
    };
    profile.scaling_factor = 1.25F;
    const auto retainedFixedSource = scalingDecisionForCreate(
        profile, true, 8, real, {1280, 720},
        SpatialScalingExtents{
            .source = {1280, 720},
            .presentation = {1920, 1080},
        },
        changedFactorContract
    );
    expect(retainedFixedSource.extents &&
            retainedFixedSource.retainedPreviousFixedSource &&
            sameExtent(retainedFixedSource.extents->source, {1280, 720}) &&
            sameExtent(
                retainedFixedSource.extents->presentation, {1920, 1080}
            ),
        "A live fixed-surface factor change must retain the exact proven prior split while WSI keeps its source");
    const auto unprovenChangedFactorRequest = scalingDecisionForCreate(
        profile, true, 8, real, {1400, 800},
        SpatialScalingExtents{
            .source = {1280, 720},
            .presentation = {1920, 1080},
        },
        changedFactorContract
    );
    expect(!unprovenChangedFactorRequest.extents &&
            !unprovenChangedFactorRequest.retainedPreviousFixedSource &&
            unprovenChangedFactorRequest.inactiveReason ==
                SpatialScalingInactiveReason::ApplicationExtentMismatch,
        "A fixed-surface factor change must reject an unproven source extent");
    auto changedPresentation = real;
    changedPresentation.currentExtent = {2560, 1440};
    const auto changedPresentationRequest = scalingDecisionForCreate(
        profile, true, 8, changedPresentation, {1280, 720},
        SpatialScalingExtents{
            .source = {1280, 720},
            .presentation = {1920, 1080},
        },
        FixedSurfaceScalingContract{
            .extents = {
                .source = {2048, 1152},
                .presentation = {2560, 1440},
            },
            .factor = 1.25F,
            .policyRevision = 8,
            .queryGeneration = 13,
        }
    );
    expect(!changedPresentationRequest.extents &&
            !changedPresentationRequest.retainedPreviousFixedSource,
        "A previous split from a different presentation extent must not be retained");
    profile.scaling_factor = 1.5F;
    const auto missingContract = scalingDecisionForCreate(
        profile, true, 7, real, {1280, 720}
    );
    expect(!missingContract.extents &&
            missingContract.inactiveReason == SpatialScalingInactiveReason::
                NoFixedCapabilityContract,
        "A fixed source request without a capability contract must fail closed");
    const auto blockedProcess = scalingDecisionForCreate(
        profile, false, 7, real, {1280, 720}, std::nullopt, fixedContract
    );
    expect(!blockedProcess.extents && blockedProcess.inactiveReason ==
            SpatialScalingInactiveReason::ProcessUnsupported,
        "A process outside the SDR scaling boundary must fail closed");

    profile.scaling_sharpness = 0.75F;
    profile.scaling_method = ls::ScalingMethod::Ls1;
    expect(scalingDecisionForCreate(
            profile, true, 7, real, {1280, 720}, std::nullopt,
            fixedContract).extents.has_value(),
        "Method and sharpness recreations must reuse an unchanged extent contract");

    auto previouslyAdvertisedCapabilities = real;
    const auto previouslyAdvertised = virtualizeSurfaceCapabilities(
        SpatialScalingPolicy{.enabled = true, .factor = 1.5F},
        previouslyAdvertisedCapabilities
    );
    expect(previouslyAdvertised && sameExtent(
            previouslyAdvertisedCapabilities.currentExtent,
            previouslyAdvertised->source),
        "A fixed-surface query must advertise the selected source extent");
    profile.scaling_factor = 2.0F;
    const auto changedPolicy = scalingDecisionForCreate(
        profile, true, 8, real,
        previouslyAdvertisedCapabilities.currentExtent,
        std::nullopt, fixedContract
    );
    expect(!changedPolicy.extents && changedPolicy.inactiveReason ==
            SpatialScalingInactiveReason::PolicyChangedAfterCapabilityQuery,
        "A stale fixed-surface request must not match a changed scaling policy");
    profile.scaling_enabled = false;
    expect(!scalingDecisionForCreate(
            profile, true, 9, real,
            previouslyAdvertisedCapabilities.currentExtent,
            std::nullopt, fixedContract).extents,
        "A fixed-surface request must not scale after the policy is disabled");
    profile.scaling_enabled = true;
    profile.scaling_factor = 1.5F;
    auto resizedSurface = real;
    resizedSurface.currentExtent = {2560, 1440};
    const auto surfaceDrift = scalingDecisionForCreate(
        profile, true, 7, resizedSurface, {1280, 720}, std::nullopt,
        fixedContract
    );
    expect(!surfaceDrift.extents && surfaceDrift.inactiveReason ==
            SpatialScalingInactiveReason::SurfaceChangedAfterCapabilityQuery,
        "A changed fixed presentation extent must invalidate the old contract");
    expect(std::string_view(spatialScalingInactiveReasonName(
            SpatialScalingInactiveReason::ProcessUnsupported)) == "process-unsupported",
        "the overlay explains a process-wide refusal by this name");
    expect(std::string_view(spatialScalingInactiveReasonName(
            SpatialScalingInactiveReason::ApplicationExtentOverrideNoSplit)) ==
            "application-extent-override-no-source-presentation-split" &&
            std::string_view(spatialScalingInactiveReasonName(
                SpatialScalingInactiveReason::SwapchainFormatUnsupported)) ==
            "swapchain-format-unsupported" &&
            std::string_view(spatialScalingInactiveReasonName(
                SpatialScalingInactiveReason::GamescopeWsiSurfaceUnproven)) ==
            "gamescope-wsi-surface-unproven" &&
            std::string_view(spatialScalingInactiveReasonName(
                SpatialScalingInactiveReason::
                    GamescopePresentationTargetUnavailable)) ==
            "gamescope-presentation-target-unavailable" &&
            std::string_view(spatialScalingInactiveReasonName(
                SpatialScalingInactiveReason::
                    GamescopePresentationTargetNoHeadroom)) ==
            "gamescope-presentation-target-no-headroom",
        "Inactive reason diagnostics must retain stable machine-readable names");

    VkSurfaceCapabilitiesKHR variableCreate{
        .currentExtent = {UINT32_MAX, UINT32_MAX},
        .minImageExtent = {16, 16},
        .maxImageExtent = {1280, 800},
    };
    const auto customFactor = scalingExtentsForCreate(
        profile, variableCreate, {640, 400}
    );
    expect(customFactor &&
            sameExtent(customFactor->source, {640, 400}) &&
            sameExtent(customFactor->presentation, {960, 600}),
        "Variable surfaces must preserve the requested source and scale the lower WSI extent");
    expect(!scalingExtentsForCreate(
            profile, variableCreate, {960, 600}, customFactor),
        "A compositor-echoed extent must not compound the scale factor");
    expect(scalingDecisionForCreate(
            profile, true, 7, variableCreate, {960, 600}, customFactor
        ).inactiveReason == SpatialScalingInactiveReason::
            VariableSurfaceFeedback,
        "Variable compositor feedback must expose a stable inactive reason");
    expect(scalingExtentsForCreate(
                profile, variableCreate, {800, 500}, customFactor
            ).has_value(),
        "A genuinely different variable source request must remain scalable");
    const auto fixedFeedbackCapabilities = fixedCapabilities(960, 600);
    expect(scalingDecisionForCreate(
            profile, true, 7, fixedFeedbackCapabilities, {960, 600},
            customFactor
        ).inactiveReason != SpatialScalingInactiveReason::
            VariableSurfaceFeedback,
        "Fixed surfaces must not enter the variable feedback policy");

    VkSurfaceCapabilitiesKHR managedVariableCreate{
        .currentExtent = {UINT32_MAX, UINT32_MAX},
        .minImageExtent = {16, 16},
        .maxImageExtent = {8192, 8192},
    };
    const SpatialScalingExtents previousManagedExtents{
        .source = {1280, 720},
        .presentation = {1920, 1080},
    };
    const auto managedPreviousPresentationRequest = scalingDecisionForCreate(
        profile, true, 7, managedVariableCreate, {1920, 1080},
        previousManagedExtents, std::nullopt, std::nullopt,
        VkExtent2D{3840, 2160}, true
    );
    expect(managedPreviousPresentationRequest.extents &&
            sameExtent(
                managedPreviousPresentationRequest.extents->source,
                {1920, 1080}
            ) &&
            sameExtent(
                managedPreviousPresentationRequest.extents->presentation,
                {2880, 1620}
            ) &&
            managedPreviousPresentationRequest.inactiveReason ==
                SpatialScalingInactiveReason::None,
        "A managed 720p-to-1080p game resolution change must remain scalable when the new source equals the previous presentation");
    const FixedSurfaceScalingContract managedChangedResolutionContract{
        .extents = *managedPreviousPresentationRequest.extents,
        .factor = profile.scaling_factor,
        .policyRevision = 7,
    };
    expect(classifySpatialCreateRelay(
            managedChangedResolutionContract, {1920, 1080}
        ) == SpatialCreateRelayDecision::Split,
        "The upper role must accept the exact managed changed-resolution create relay");
    expect(classifySpatialCreateRelay(
            managedChangedResolutionContract, {1280, 720}
        ) == SpatialCreateRelayDecision::Unavailable,
        "A lower-only Gamescope extent mutation must still fail the upper create relay closed");

    const auto retainedFeedback = committedVariableSurfaceScalingExtents(
        customFactor, true, true, false, true, false,
        {960, 600}, {960, 600}
    );
    expect(retainedFeedback &&
            sameExtent(retainedFeedback->source, customFactor->source) &&
            sameExtent(
                retainedFeedback->presentation, customFactor->presentation
            ),
        "A successful native feedback-guard recreation must retain the prior pair");
    const auto replacement = committedVariableSurfaceScalingExtents(
        retainedFeedback, true, true, true, false, false,
        {800, 500}, {1200, 750}
    );
    expect(replacement && sameExtent(replacement->source, {800, 500}) &&
            sameExtent(replacement->presentation, {1200, 750}),
        "A genuinely different successful source must replace prior feedback state");
    expect(!committedVariableSurfaceScalingExtents(
            replacement, true, true, false, false, false,
            {1200, 750}, {1200, 750}),
        "A successful unsuppressed native recreation must clear variable state");
    expect(!committedVariableSurfaceScalingExtents(
            replacement, true, false, false, false, false,
            {1200, 750}, {1200, 750}),
        "A successful fixed-surface recreation must clear variable state");
    expect(!committedVariableSurfaceScalingExtents(
            replacement, false, true, false, false, false,
            {1200, 750}, {1200, 750}),
        "An inactive profile must clear variable feedback state");

    const SpatialScalingExtents sameSourceFourK{
        .source = {1920, 1080},
        .presentation = {3840, 2160},
    };
    const auto factorDownshiftRollback =
        committedVariableSurfaceRollbackExtents(
            sameSourceFourK, std::nullopt, true, true, true, false, false, false,
            {1920, 1080}, {2880, 1620}
        );
    expect(factorDownshiftRollback && sameExtent(
            factorDownshiftRollback->presentation, {3840, 2160}),
        "A successful same-source factor downshift must retain one rollback envelope");
    const auto duplicateDownshiftCommit =
        committedVariableSurfaceRollbackExtents(
            SpatialScalingExtents{
                .source = {1920, 1080},
                .presentation = {2880, 1620},
            },
            factorDownshiftRollback, true, true, true, false, false, false,
            {1920, 1080}, {2880, 1620}
        );
    expect(duplicateDownshiftCommit && sameExtent(
            duplicateDownshiftCommit->presentation, {3840, 2160}),
        "The second split role's duplicate commit must retain the rollback envelope");
    expect(!committedVariableSurfaceRollbackExtents(
            SpatialScalingExtents{
                .source = {1920, 1080},
                .presentation = {2880, 1620},
            },
            duplicateDownshiftCommit, true, true, true, false, false, false,
            {1920, 1080}, {3840, 2160}),
        "Reaching the proven maximum must consume the rollback envelope");
    expect(!committedVariableSurfaceRollbackExtents(
            sameSourceFourK, std::nullopt, true, true, true, false, false, true,
            {1920, 1080}, {2880, 1620}),
        "A memory-forced shrink must not create a future admission bypass");

    const SpatialScalingExtents sameSourceIntermediate{
        .source = {1920, 1080},
        .presentation = {3072, 1728},
    };
    const auto nativeResolutionCurrent =
        committedVariableSurfaceScalingExtents(
            sameSourceIntermediate, true, true, false, false, true,
            {1920, 1080}, {1920, 1080}
        );
    expect(nativeResolutionCurrent && sameExtent(
            nativeResolutionCurrent->presentation, {3072, 1728}),
        "Native Resolution must retain the same-source current envelope for the next live factor edit");
    const auto nativeResolutionRollback =
        committedVariableSurfaceRollbackExtents(
            sameSourceIntermediate, factorDownshiftRollback,
            true, true, false, false, true, false,
            {1920, 1080}, {1920, 1080}
        );
    expect(nativeResolutionRollback && sameExtent(
            nativeResolutionRollback->presentation, {3840, 2160}),
        "Native Resolution must retain the same-source proven maximum while live memory accounting settles");
    expect(!committedVariableSurfaceScalingExtents(
            sameSourceIntermediate, true, true, false, false, true,
            {2560, 1440}, {2560, 1440}),
        "Native Resolution must not carry an envelope across a source change");
    expect(!committedVariableSurfaceRollbackExtents(
            sameSourceIntermediate, factorDownshiftRollback,
            true, true, false, false, true, false,
            {2560, 1440}, {2560, 1440}),
        "Native Resolution must not carry rollback proof across a source change");
    const auto intermediateUpshiftRollback =
        committedVariableSurfaceRollbackExtents(
            SpatialScalingExtents{
                .source = {1920, 1080},
                .presentation = {2880, 1620},
            },
            factorDownshiftRollback, true, true, true, false, false, false,
            {1920, 1080}, {3072, 1728}
        );
    expect(intermediateUpshiftRollback && sameExtent(
            intermediateUpshiftRollback->presentation, {3840, 2160}),
        "An intermediate factor step must retain the proven maximum until it is reached");

    profile.scaling_factor = 2.0F;
    const auto clampedCustomFactor = scalingExtentsForCreate(
        profile, variableCreate, {800, 600}
    );
    expect(clampedCustomFactor &&
            sameExtent(clampedCustomFactor->presentation, {1066, 800}),
        "Variable-surface scaling must preserve aspect ratio at the WSI maximum");

    expect(!scalingExtentsForCreate(
            profile, variableCreate, {1280, 800}),
        "A variable surface with no enlargement headroom must fail closed");
    expect(scalingDecisionForCreate(
            profile, true, 7, variableCreate, {1280, 800}
        ).inactiveReason == SpatialScalingInactiveReason::
            VariableSurfaceNoHeadroom,
        "Variable maximum-extent exhaustion must expose a stable inactive reason");

    VkSurfaceCapabilitiesKHR largeVariableCreate{
        .currentExtent = {UINT32_MAX, UINT32_MAX},
        .minImageExtent = {16, 16},
        .maxImageExtent = {8192, 8192},
    };
    profile.scaling_factor = 1.8F;
    const auto unboundedVariablePresentation = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {1280, 720}
    );
    expect(unboundedVariablePresentation.extents && sameExtent(
            unboundedVariablePresentation.extents->presentation,
            {2302, 1294}
        ),
        "A standalone variable surface without a proven output must retain the requested factor");
    const auto missingRequiredGamescopeTarget = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {1280, 720},
        std::nullopt, std::nullopt, std::nullopt, std::nullopt, true
    );
    expect(!missingRequiredGamescopeTarget.extents &&
            missingRequiredGamescopeTarget.inactiveReason ==
                SpatialScalingInactiveReason::
                    GamescopePresentationTargetUnavailable,
        "A managed variable Gamescope surface without a proven target must fail closed");
    const auto deckNoHeadroom = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {1280, 720},
        std::nullopt, std::nullopt, std::nullopt,
        VkExtent2D{1280, 800}, true
    );
    expect(!deckNoHeadroom.extents &&
            deckNoHeadroom.gamescopePresentationTargetConstrained &&
            deckNoHeadroom.inactiveReason == SpatialScalingInactiveReason::
                GamescopePresentationTargetNoHeadroom,
        "A Deck 720p source must not supersample past its 1280x800 output");
    const auto deckConstrained = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {960, 540},
        std::nullopt, std::nullopt, std::nullopt,
        VkExtent2D{1280, 800}, true
    );
    expect(deckConstrained.extents &&
            deckConstrained.gamescopePresentationTargetConstrained &&
            sameExtent(deckConstrained.extents->source, {960, 540}) &&
            sameExtent(deckConstrained.extents->presentation, {1280, 720}),
        "A Deck variable surface must aspect-fit scaling into the real output ceiling");
    profile.scaling_supersampling = true;
    const auto deckSupersampled = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {960, 540},
        std::nullopt, std::nullopt, std::nullopt,
        VkExtent2D{1280, 800}, true
    );
    expect(deckSupersampled.extents &&
            !deckSupersampled.gamescopePresentationTargetConstrained &&
            deckSupersampled.gamescopePresentationTargetBypassed &&
            sameExtent(
                deckSupersampled.extents->presentation, {1726, 970}
            ),
        "Quality supersampling must deliberately exceed a proven Deck output target");
    expect(!variableSurfaceSupersamplingChangePreservesEffectiveExtents(
            true, true, {960, 540}, {1280, 720}, 1.8F,
            false, true, VkExtent2D{1280, 800}),
        "Enabling supersampling above a clamped target must require an extent transition");
    expect(!variableSurfaceSupersamplingChangePreservesEffectiveExtents(
            true, false, {1280, 720}, {1280, 720}, 1.8F,
            false, true, VkExtent2D{1280, 800}),
        "Enabling supersampling on a native variable surface must request the extent transition which can activate scaling");
    expect(variableSurfaceSupersamplingChangePreservesEffectiveExtents(
            false, true, {960, 540}, {1280, 720}, 1.8F,
            false, true, VkExtent2D{1280, 800}),
        "A fixed surface must treat supersampling as a live no-op");
    expect(std::string_view(spatialScalingRuntimeInactiveReason(
            false,
            true,
            1.5F,
            SpatialScalingInactiveReason::VariableSurfaceMemoryBudget
        )) == "variable-surface-memory-budget" &&
            spatialScalingRuntimeInactiveReason(
                true,
                true,
                1.5F,
                SpatialScalingInactiveReason::VariableSurfaceMemoryBudget
            ) == nullptr &&
            spatialScalingRuntimeInactiveReason(
                false, true, 1.5F, SpatialScalingInactiveReason::None
            ) == nullptr &&
            spatialScalingRuntimeInactiveReason(
                false, false,
                1.5F,
                SpatialScalingInactiveReason::VariableSurfaceMemoryBudget
            ) == nullptr &&
            std::string_view(spatialScalingRuntimeInactiveReason(
                false, true, 1.0F,
                SpatialScalingInactiveReason::VariableSurfaceMemoryBudget
            )) == "factor-not-upscaling",
        "Runtime status must expose an inactive policy reason only while spatial scaling is requested and inactive");
    profile.scaling_supersampling = false;
    const auto deckBelowCeiling = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {640, 360},
        std::nullopt, std::nullopt, std::nullopt,
        VkExtent2D{1280, 800}, true
    );
    expect(deckBelowCeiling.extents &&
            !deckBelowCeiling.gamescopePresentationTargetConstrained &&
            sameExtent(deckBelowCeiling.extents->presentation, {1150, 646}),
        "A requested factor below the Deck output ceiling must remain unchanged");
    const auto dockedConstrained = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {1280, 720},
        std::nullopt, std::nullopt, std::nullopt,
        VkExtent2D{1920, 1080}, true
    );
    expect(dockedConstrained.extents &&
            dockedConstrained.gamescopePresentationTargetConstrained &&
            sameExtent(
                dockedConstrained.extents->presentation, {1920, 1080}
            ),
        "A docked target must cap scaling without changing source aspect ratio");
    expect(variableSurfaceFactorChangePreservesEffectiveExtents(
            true, true, {960, 540}, {1280, 720}, 1.8F, 1.5F),
        "A live factor edit that still reaches the Gamescope ceiling must avoid redundant reconstruction");
    profile.scaling_factor = 2.0F;
    constexpr VkDeviceSize gibibyte = uint64_t{1024} * 1024 * 1024;
    const auto twoGiB = memoryProperties(2 * gibibyte);
    const auto eightGiB = memoryProperties(8 * gibibyte);
    const auto twentyFourGiB = memoryProperties(24 * gibibyte);
    expect(largestDeviceLocalHeapBytes(eightGiB) == 8 * gibibyte,
        "The allocation envelope must use the largest device-local heap");
    expect(variablePresentationPixelBudget(twoGiB) ==
            minimumVariablePresentationPixels,
        "Low-memory devices must retain the baseline 4K presentation tier");
    expect(variablePresentationPixelBudget(eightGiB) == 11'184'810,
        "An 8 GiB heap must receive the conservative variable-presentation budget");
    expect(variablePresentationPixelBudget(twentyFourGiB) == 33'554'432,
        "A 24 GiB heap must admit the 8K presentation tier");
    expect(variablePresentationPixelBudget(
            VkPhysicalDeviceMemoryProperties{}) == 0,
        "A device without a local heap must fail the allocation envelope closed");

    VkPhysicalDeviceMemoryBudgetPropertiesEXT ampleLiveBudget{
        .sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT,
    };
    ampleLiveBudget.heapBudget[0] = 7 * gibibyte;
    ampleLiveBudget.heapUsage[0] = 1 * gibibyte;
    const auto ampleAdmission = variablePresentationMemoryAdmission(
        eightGiB, &ampleLiveBudget
    );
    expect(ampleAdmission.livePixelBudget &&
            ampleAdmission.effectivePixelBudget ==
                ampleAdmission.staticPixelBudget &&
            ampleAdmission.heapBudgetBytes == 7 * gibibyte &&
            ampleAdmission.heapUsageBytes == 1 * gibibyte,
        "Ample live headroom must retain the conservative static ceiling");

    VkPhysicalDeviceMemoryBudgetPropertiesEXT fourGiBLiveBudget{
        .sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT,
    };
    fourGiBLiveBudget.heapBudget[0] = 4 * gibibyte;
    fourGiBLiveBudget.heapUsage[0] = 1 * gibibyte;
    const auto fourGiBAdmission = variablePresentationMemoryAdmission(
        eightGiB, &fourGiBLiveBudget
    );
    VkPhysicalDeviceMemoryBudgetPropertiesEXT fiveGiBLiveBudget{
        .sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT,
    };
    fiveGiBLiveBudget.heapBudget[0] = 5 * gibibyte;
    fiveGiBLiveBudget.heapUsage[0] = 1 * gibibyte;
    const auto fiveGiBAdmission = variablePresentationMemoryAdmission(
        eightGiB, &fiveGiBLiveBudget
    );
    VkPhysicalDeviceMemoryBudgetPropertiesEXT deckObservedLiveBudget{
        .sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT,
    };
    deckObservedLiveBudget.heapBudget[0] = 6561 * uint64_t{1024} * 1024;
    deckObservedLiveBudget.heapUsage[0] = 1 * gibibyte;
    const auto deckObservedAdmission = variablePresentationMemoryAdmission(
        eightGiB, &deckObservedLiveBudget
    );
    VkPhysicalDeviceMemoryBudgetPropertiesEXT eightGiBLiveBudget{
        .sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT,
    };
    eightGiBLiveBudget.heapBudget[0] = 8 * gibibyte;
    eightGiBLiveBudget.heapUsage[0] = 1 * gibibyte;
    const auto eightGiBAdmission = variablePresentationMemoryAdmission(
        eightGiB, &eightGiBLiveBudget
    );
    expect(fourGiBAdmission.reservedHeadroomBytes ==
                minimumVariablePresentationLiveReserve &&
            fiveGiBAdmission.reservedHeadroomBytes ==
                minimumVariablePresentationLiveReserve &&
            deckObservedAdmission.reservedHeadroomBytes ==
                deckObservedLiveBudget.heapBudget[0] /
                    variablePresentationLiveReserveDivisor &&
            eightGiBAdmission.reservedHeadroomBytes ==
                eightGiBLiveBudget.heapBudget[0] /
                    variablePresentationLiveReserveDivisor,
        "Deck-shaped live budgets must use the 512 MiB floor through 5 GiB and the 10% reserve above it");
    expect(fourGiBAdmission.livePixelBudget &&
            fiveGiBAdmission.livePixelBudget &&
            deckObservedAdmission.livePixelBudget &&
            eightGiBAdmission.livePixelBudget &&
            *fourGiBAdmission.livePixelBudget <
                *fiveGiBAdmission.livePixelBudget &&
            *fiveGiBAdmission.livePixelBudget <
                *deckObservedAdmission.livePixelBudget &&
            *deckObservedAdmission.livePixelBudget <
                *eightGiBAdmission.livePixelBudget,
        "Increasing Deck-shaped driver budgets must monotonically increase live admission at equal usage");

    VkPhysicalDeviceMemoryBudgetPropertiesEXT pressuredLiveBudget{
        .sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT,
    };
    pressuredLiveBudget.heapBudget[0] = 7 * gibibyte;
    pressuredLiveBudget.heapUsage[0] = 4 * gibibyte;
    const auto pressuredAdmission = variablePresentationMemoryAdmission(
        eightGiB, &pressuredLiveBudget
    );
    expect(pressuredAdmission.livePixelBudget &&
            pressuredAdmission.effectivePixelBudget ==
                *pressuredAdmission.livePixelBudget &&
            pressuredAdmission.effectivePixelBudget <
                pressuredAdmission.staticPixelBudget &&
            pressuredAdmission.effectivePixelBudget >=
                minimumVariablePresentationPixels,
        "Current driver pressure must tighten the static allocation ceiling without discarding a safe 4K envelope");

    VkPhysicalDeviceMemoryBudgetPropertiesEXT exhaustedLiveBudget{
        .sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT,
    };
    exhaustedLiveBudget.heapBudget[0] = 7 * gibibyte;
    exhaustedLiveBudget.heapUsage[0] = 6 * gibibyte;
    const auto exhaustedAdmission = variablePresentationMemoryAdmission(
        eightGiB, &exhaustedLiveBudget
    );
    expect(exhaustedAdmission.livePixelBudget &&
            exhaustedAdmission.effectivePixelBudget <
                minimumVariablePresentationPixels,
        "A live budget under pressure must not inherit the static 4K floor");
    const auto exhaustedResourceAdmission =
        variablePresentationResourceAdmission(
            exhaustedAdmission,
            {1920, 1080},
            VK_FORMAT_A2B10G10R10_UNORM_PACK32,
            6,
            2
        );
    expect(exhaustedResourceAdmission.livePixelBudget &&
            exhaustedResourceAdmission.effectivePixelBudget <
                minimumVariablePresentationPixels,
        "The resource-graph admission must still reject 4K when the post-reserve heap cannot hold its WSI, scaler, and FG resources");
    const auto fourKUnderPressure = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {1920, 1080},
        std::nullopt, std::nullopt,
        uniformPresentationBudgets(exhaustedResourceAdmission.effectivePixelBudget)
    );
    expect(!fourKUnderPressure.extents &&
            fourKUnderPressure.inactiveReason ==
                SpatialScalingInactiveReason::VariableSurfaceMemoryBudget,
        "A normally supported 4K envelope must fail closed when the live driver budget cannot admit it");

    constexpr VkDeviceSize mebibyte = uint64_t{1024} * 1024;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT observedRe4LiveBudget{
        .sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT,
    };
    observedRe4LiveBudget.heapBudget[0] = 6561 * mebibyte;
    observedRe4LiveBudget.heapUsage[0] = 5086 * mebibyte;
    const auto observedRe4MemoryAdmission =
        variablePresentationMemoryAdmission(
            eightGiB, &observedRe4LiveBudget
        );
    const auto observedRe4ResourceAdmission =
        variablePresentationResourceAdmission(
            observedRe4MemoryAdmission,
            {2560, 1440},
            VK_FORMAT_A2B10G10R10_UNORM_PACK32,
            6,
            2
        );
    expect(observedRe4ResourceAdmission.fixedSourceBytes ==
            variablePresentationFixedAllocationBytes +
                uint64_t{2560} * 1440 * 96 &&
            observedRe4ResourceAdmission.presentationBytesPerPixel == 32 &&
            observedRe4ResourceAdmission.effectivePixelBudget >=
                minimumVariablePresentationPixels,
        "The measured RE4 1440p resource graph must admit a 4K packed-10-bit WSI replacement inside the driver's post-reserve headroom");
    profile.scaling_factor = 1.5F;
    const auto observedRe4FourK = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {2560, 1440},
        std::nullopt, std::nullopt,
        uniformPresentationBudgets(observedRe4ResourceAdmission.effectivePixelBudget),
        VkExtent2D{3840, 2160}, true,
        observedRe4MemoryAdmission.staticPixelBudget
    );
    expect(observedRe4FourK.extents &&
            sameExtent(
                observedRe4FourK.extents->presentation, {3840, 2160}
            ) &&
            !observedRe4FourK.memoryBudgetConstrained,
        "A late 1440p-to-4K activation must not depend on whether the game allocated its steady-state memory before the factor changed");
    const auto expensiveRe4ResourceAdmission =
        variablePresentationResourceAdmission(
            observedRe4MemoryAdmission,
            {2560, 1440},
            VK_FORMAT_R16G16B16A16_SFLOAT,
            6,
            4
        );
    expect(expensiveRe4ResourceAdmission.livePixelBudget &&
            expensiveRe4ResourceAdmission.effectivePixelBudget <
                minimumVariablePresentationPixels,
        "The same live headroom must remain sensitive to a 64-bit WSI and the maximum generated-frame capacity");
    profile.scaling_factor = 2.0F;
    const SpatialScalingExtents provenFourK{
        .source = {2560, 1440},
        .presentation = {3840, 2160},
    };
    const auto raisedFactorRetainsProvenFourK = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {2560, 1440},
        provenFourK, std::nullopt,
        uniformPresentationBudgets(exhaustedAdmission.effectivePixelBudget),
        std::nullopt, false, exhaustedAdmission.staticPixelBudget
    );
    expect(raisedFactorRetainsProvenFourK.extents &&
            raisedFactorRetainsProvenFourK.reusedPreviousPresentationBudget &&
            raisedFactorRetainsProvenFourK.memoryBudgetConstrained &&
            sameExtent(
                raisedFactorRetainsProvenFourK.extents->presentation,
                provenFourK.presentation
            ),
        "A tighter live reading must constrain a raised factor to the proven running envelope instead of disabling scaling");
    profile.scaling_factor = 1.2F;
    const auto reducedFactorShrinksInsideProvenFourK = scalingDecisionForCreate(
        profile, true, 8, largeVariableCreate, {2560, 1440},
        provenFourK, std::nullopt,
        uniformPresentationBudgets(exhaustedAdmission.effectivePixelBudget),
        std::nullopt, false, exhaustedAdmission.staticPixelBudget
    );
    expect(reducedFactorShrinksInsideProvenFourK.extents &&
            reducedFactorShrinksInsideProvenFourK.
                reusedPreviousPresentationBudget &&
            !reducedFactorShrinksInsideProvenFourK.
                reusedPreviousDownshiftEnvelope &&
            !reducedFactorShrinksInsideProvenFourK.
                memoryBudgetConstrained &&
            sameExtent(
                reducedFactorShrinksInsideProvenFourK.extents->presentation,
                {3072, 1728}
            ),
        "Reducing a proven live extent must remain admitted even when the driver's released-allocation accounting lags");
    profile.scaling_factor = 2.0F;
    const SpatialScalingExtents currentSameSourceDownshift{
        .source = {1920, 1080},
        .presentation = {2880, 1620},
    };
    const auto factorRoundTripRestoresProvenFourK = scalingDecisionForCreate(
        profile, true, 9, largeVariableCreate, {1920, 1080},
        currentSameSourceDownshift, std::nullopt,
        uniformPresentationBudgets(exhaustedAdmission.effectivePixelBudget),
        std::nullopt, false, exhaustedAdmission.staticPixelBudget,
        sameSourceFourK
    );
    expect(factorRoundTripRestoresProvenFourK.extents &&
            factorRoundTripRestoresProvenFourK.
                reusedPreviousPresentationBudget &&
            factorRoundTripRestoresProvenFourK.
                reusedRollbackPresentationBudget &&
            !factorRoundTripRestoresProvenFourK.memoryBudgetConstrained &&
            sameExtent(
                factorRoundTripRestoresProvenFourK.extents->presentation,
                {3840, 2160}
            ),
        "A 2x to 1.5x to 2x same-source round trip must restore its one-step proven 4K envelope while live accounting lags");
    const auto lowerSourceReusesProvenFourK = scalingDecisionForCreate(
        profile, true, 9, largeVariableCreate, {1920, 1080},
        provenFourK, std::nullopt, uniformPresentationBudgets(exhaustedAdmission.effectivePixelBudget),
        std::nullopt, false, exhaustedAdmission.staticPixelBudget
    );
    expect(lowerSourceReusesProvenFourK.extents &&
            lowerSourceReusesProvenFourK.reusedPreviousPresentationBudget &&
            lowerSourceReusesProvenFourK.reusedPreviousDownshiftEnvelope &&
            !lowerSourceReusesProvenFourK.memoryBudgetConstrained &&
            sameExtent(
                lowerSourceReusesProvenFourK.extents->source, {1920, 1080}
            ) &&
            sameExtent(
                lowerSourceReusesProvenFourK.extents->presentation,
                provenFourK.presentation
            ),
        "A lower source must reuse an already-proven presentation envelope while released-allocation accounting lags");
    const auto ultrawideDownshiftFitsInsideProvenFourK =
        scalingDecisionForCreate(
            profile, true, 9, largeVariableCreate, {2560, 1080},
            provenFourK, std::nullopt,
            uniformPresentationBudgets(exhaustedAdmission.effectivePixelBudget),
            std::nullopt, false, exhaustedAdmission.staticPixelBudget
        );
    expect(ultrawideDownshiftFitsInsideProvenFourK.extents &&
            ultrawideDownshiftFitsInsideProvenFourK.
                reusedPreviousPresentationBudget &&
            ultrawideDownshiftFitsInsideProvenFourK.
                reusedPreviousDownshiftEnvelope &&
            ultrawideDownshiftFitsInsideProvenFourK.
                memoryBudgetConstrained &&
            sameExtent(
                ultrawideDownshiftFitsInsideProvenFourK.extents->presentation,
                {3840, 1620}
            ),
        "A lower ultrawide source must preserve aspect ratio while remaining inside the proven presentation envelope");
    const auto largerSourceRequiresFreshAdmission = scalingDecisionForCreate(
        profile, true, 9, largeVariableCreate, {2560, 1440},
        SpatialScalingExtents{
            .source = {1920, 1080},
            .presentation = {3840, 2160},
        },
        std::nullopt, uniformPresentationBudgets(exhaustedAdmission.effectivePixelBudget),
        std::nullopt, false, exhaustedAdmission.staticPixelBudget
    );
    expect(!largerSourceRequiresFreshAdmission.extents &&
            !largerSourceRequiresFreshAdmission.
                reusedPreviousPresentationBudget &&
            !largerSourceRequiresFreshAdmission.
                reusedPreviousDownshiftEnvelope &&
            largerSourceRequiresFreshAdmission.inactiveReason ==
                SpatialScalingInactiveReason::VariableSurfaceMemoryBudget,
        "A larger source must not borrow a smaller source's live allocation proof");
    expect(spatialScalingAdmissionRetryEligible(
            SpatialScalingInactiveReason::VariableSurfaceMemoryBudget,
            sameSourceFourK, VkExtent2D{2560, 1440}, 1.5F) &&
            !spatialScalingAdmissionRetryEligible(
                SpatialScalingInactiveReason::VariableSurfaceMemoryBudget,
                sameSourceFourK, VkExtent2D{2560, 1440}, 2.0F) &&
            !spatialScalingAdmissionRetryEligible(
                SpatialScalingInactiveReason::VariableSurfaceMemoryBudget,
                std::nullopt, VkExtent2D{2560, 1440}, 1.5F) &&
            !spatialScalingAdmissionRetryEligible(
                SpatialScalingInactiveReason::VariableSurfaceNoHeadroom,
                sameSourceFourK, VkExtent2D{2560, 1440}, 1.5F),
        "scaling admission retry did not stay inside a proven same-placement envelope");

    constexpr uint64_t measuredTransitionLivePixelBudget = 2'523'785;
    const auto largerSourceKeepsProvenFourKWithinLiveGrowthHeadroom =
        scalingDecisionForCreate(
            profile, true, 10, largeVariableCreate, {2560, 1440},
            sameSourceFourK, std::nullopt,
            uniformPresentationBudgets(measuredTransitionLivePixelBudget),
            VkExtent2D{3840, 2160}, true,
            variablePresentationPixelBudget(eightGiB)
        );
    expect(largerSourceKeepsProvenFourKWithinLiveGrowthHeadroom.extents &&
            largerSourceKeepsProvenFourKWithinLiveGrowthHeadroom.
                reusedPreviousPresentationBudget &&
            largerSourceKeepsProvenFourKWithinLiveGrowthHeadroom.
                reusedPreviousSourceGrowthHeadroom &&
            !largerSourceKeepsProvenFourKWithinLiveGrowthHeadroom.
                reusedPreviousDownshiftEnvelope &&
            !largerSourceKeepsProvenFourKWithinLiveGrowthHeadroom.
                memoryBudgetConstrained &&
            sameExtent(
                largerSourceKeepsProvenFourKWithinLiveGrowthHeadroom.
                    extents->source,
                {2560, 1440}
            ) &&
            sameExtent(
                largerSourceKeepsProvenFourKWithinLiveGrowthHeadroom.
                    extents->presentation,
                {3840, 2160}
            ),
        "A larger source may retain a proven 4K output only when its incremental area fits live headroom");
    const auto coldLargerSourceStillRequiresFullAdmission =
        scalingDecisionForCreate(
            profile, true, 10, largeVariableCreate, {2560, 1440},
            std::nullopt, std::nullopt,
            uniformPresentationBudgets(measuredTransitionLivePixelBudget),
            VkExtent2D{3840, 2160}, true,
            variablePresentationPixelBudget(eightGiB)
        );
    expect(!coldLargerSourceStillRequiresFullAdmission.extents &&
            !coldLargerSourceStillRequiresFullAdmission.
                reusedPreviousSourceGrowthHeadroom &&
            coldLargerSourceStillRequiresFullAdmission.inactiveReason ==
                SpatialScalingInactiveReason::VariableSurfaceMemoryBudget,
        "A cold larger source must not receive transition-only presentation proof");

    const SpatialScalingExtents measuredCurrentDownshift{
        .source = {2560, 1440},
        .presentation = {3072, 1728},
    };
    profile.scaling_factor = 1.2F;
    const auto measuredNativeToPreviousFactor = scalingDecisionForCreate(
        profile, true, 11, largeVariableCreate, {2560, 1440},
        measuredCurrentDownshift, std::nullopt,
        uniformPresentationBudgets(measuredTransitionLivePixelBudget),
        VkExtent2D{3840, 2160}, true,
        variablePresentationPixelBudget(eightGiB), provenFourK
    );
    expect(measuredNativeToPreviousFactor.extents &&
            measuredNativeToPreviousFactor.
                reusedRollbackPresentationBudget &&
            sameExtent(
                measuredNativeToPreviousFactor.extents->presentation,
                {3072, 1728}
            ),
        "The observed Native Resolution to 1.2x step must restore its exact previously running extent");
    profile.scaling_factor = 1.3F;
    const auto measuredIntermediateFactor = scalingDecisionForCreate(
        profile, true, 12, largeVariableCreate, {2560, 1440},
        measuredCurrentDownshift, std::nullopt,
        uniformPresentationBudgets(measuredTransitionLivePixelBudget),
        VkExtent2D{3840, 2160}, true,
        variablePresentationPixelBudget(eightGiB), provenFourK
    );
    expect(measuredIntermediateFactor.extents &&
            measuredIntermediateFactor.reusedRollbackPresentationBudget &&
            sameExtent(
                measuredIntermediateFactor.extents->presentation,
                {3326, 1870}
            ),
        "An intermediate 1.3x step must remain inside the retained proven 4K envelope");
    const auto measuredRetainedMaximum =
        committedVariableSurfaceRollbackExtents(
            measuredCurrentDownshift, provenFourK,
            true, true, true, false, false, false,
            {2560, 1440}, {3326, 1870}
        );
    expect(measuredRetainedMaximum && sameExtent(
            measuredRetainedMaximum->presentation, {3840, 2160}),
        "An intermediate successful upshift must retain the measured 4K maximum");
    profile.scaling_factor = 1.5F;
    const auto measuredReturnToFourK = scalingDecisionForCreate(
        profile, true, 13, largeVariableCreate, {2560, 1440},
        SpatialScalingExtents{
            .source = {2560, 1440},
            .presentation = {3326, 1870},
        },
        std::nullopt, uniformPresentationBudgets(measuredTransitionLivePixelBudget),
        VkExtent2D{3840, 2160}, true,
        variablePresentationPixelBudget(eightGiB), measuredRetainedMaximum
    );
    expect(measuredReturnToFourK.extents &&
            measuredReturnToFourK.reusedRollbackPresentationBudget &&
            sameExtent(
                measuredReturnToFourK.extents->presentation,
                {3840, 2160}
            ),
        "The observed 1.2x to 1.3x to 1.5x sequence must recover its proven 4K output under lagging live accounting");

    profile.scaling_factor = 2.0F;
    const auto staticOnlyAdmission = variablePresentationMemoryAdmission(
        eightGiB
    );
    expect(!staticOnlyAdmission.livePixelBudget &&
            staticOnlyAdmission.effectivePixelBudget ==
                variablePresentationPixelBudget(eightGiB),
        "A driver without VK_EXT_memory_budget must retain the deterministic static fallback");

    const auto fourKPresentation = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {1920, 1080},
        std::nullopt, std::nullopt,
        uniformPresentationBudgets(variablePresentationPixelBudget(eightGiB))
    );
    expect(fourKPresentation.extents && sameExtent(
            fourKPresentation.extents->presentation, {3840, 2160}),
        "An 8 GiB device must retain exact 1080p-to-4K scaling");
    const auto coldFiveKUsesBaseline = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {2560, 1440},
        std::nullopt, std::nullopt,
        uniformPresentationBudgets(variablePresentationPixelBudget(eightGiB))
    );
    expect(coldFiveKUsesBaseline.extents &&
            coldFiveKUsesBaseline.usedBaselinePresentationBudget &&
            coldFiveKUsesBaseline.memoryBudgetConstrained &&
            !coldFiveKUsesBaseline.reusedPreviousPresentationBudget &&
            sameExtent(
                coldFiveKUsesBaseline.extents->source, {2560, 1440}
            ) &&
            sameExtent(
                coldFiveKUsesBaseline.extents->presentation, {3840, 2160}
            ),
        "A cold 1440p launch must use the deterministic 4K presentation envelope");
    expect(variableSurfaceFactorChangePreservesEffectiveExtents(
            true, true, {2560, 1440}, {3840, 2160}, 2.0F, 1.8F),
        "A factor edit above an active variable-surface ceiling must preserve the effective extents");
    expect(variableSurfaceFactorChangePreservesEffectiveExtents(
            true, true, {2560, 1440}, {3840, 2160}, 2.0F, 1.5F),
        "A factor edit exactly matching an active variable-surface ceiling must preserve the effective extents");
    expect(!variableSurfaceFactorChangePreservesEffectiveExtents(
            true, true, {2560, 1440}, {3840, 2160}, 2.0F, 1.4F),
        "A factor edit below an active variable-surface ceiling must require new extents");
    expect(!variableSurfaceFactorChangePreservesEffectiveExtents(
            false, true, {2560, 1440}, {3840, 2160}, 2.0F, 1.8F),
        "A fixed surface must retain its factor-bound capability contract");
    expect(!variableSurfaceFactorChangePreservesEffectiveExtents(
            true, true, {1280, 720}, {1920, 1080}, 1.5F, 1.8F),
        "An unconstrained variable surface must recreate when its factor changes");
    const auto fiveKAfterFourKIsIdentical = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {2560, 1440},
        SpatialScalingExtents{
            .source = {1920, 1080},
            .presentation = {3840, 2160},
        },
        std::nullopt,
        uniformPresentationBudgets(variablePresentationPixelBudget(eightGiB))
    );
    expect(fiveKAfterFourKIsIdentical.extents &&
            fiveKAfterFourKIsIdentical.usedBaselinePresentationBudget &&
            !fiveKAfterFourKIsIdentical.reusedPreviousPresentationBudget &&
            sameExtent(
                fiveKAfterFourKIsIdentical.extents->source, {2560, 1440}
            ) &&
            sameExtent(
                fiveKAfterFourKIsIdentical.extents->presentation,
                coldFiveKUsesBaseline.extents->presentation
            ),
        "A prior 1080p swapchain must not change the 1440p allocation decision");
    const auto eightKRejected = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {3840, 2160},
        std::nullopt, std::nullopt,
        uniformPresentationBudgets(variablePresentationPixelBudget(eightGiB))
    );
    expect(!eightKRejected.extents && eightKRejected.inactiveReason ==
            SpatialScalingInactiveReason::VariableSurfaceMemoryBudget,
        "An 8 GiB device must not allocate an 8K lower swapchain");
    const auto nonWidescreen = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {1280, 1024},
        std::nullopt, std::nullopt,
        uniformPresentationBudgets(variablePresentationPixelBudget(eightGiB))
    );
    expect(nonWidescreen.extents && sameExtent(
            nonWidescreen.extents->presentation, {2560, 2048}),
        "Allocation safety must retain valid 5:4 source scaling");
    const auto eightKPresentation = scalingDecisionForCreate(
        profile, true, 7, largeVariableCreate, {3840, 2160},
        std::nullopt, std::nullopt,
        uniformPresentationBudgets(variablePresentationPixelBudget(twentyFourGiB))
    );
    expect(eightKPresentation.extents && sameExtent(
            eightKPresentation.extents->presentation, {7680, 4320}),
        "A 24 GiB device must retain exact 4K-to-8K scaling");

    profile.scaling_factor = std::numeric_limits<float>::infinity();
    expect(!selectSpatialScalingExtents(
            profile, fixedCapabilities(1920, 1080)),
        "A non-finite factor must fail closed");

    profile.scaling_factor = 2.01F;
    expect(!selectSpatialScalingExtents(
            profile, fixedCapabilities(1920, 1080)),
        "An invalid factor must fail closed even after parser validation");

    ls::GameConf scalingOnlyProfile{
        .frame_generation_enabled = false,
        .scaling_enabled = true,
    };
    VkSwapchainCreateInfoKHR scalingOnlyCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = 3,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
    };
    const bool scalingOnlyPrivateTransport =
        applySwapchainCreateProvisioning(
            scalingOnlyProfile, 0, scalingOnlyCreate,
            false, true, false
        );
    expect(!scalingOnlyPrivateTransport &&
            scalingOnlyCreate.minImageCount == 3 &&
            scalingOnlyCreate.presentMode == VK_PRESENT_MODE_MAILBOX_KHR,
        "Standalone scaling must preserve WSI image count and present mode");
    expect((scalingOnlyCreate.imageUsage &
            (VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
             VK_IMAGE_USAGE_TRANSFER_DST_BIT)) ==
            (VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
             VK_IMAGE_USAGE_TRANSFER_DST_BIT),
        "Standalone scaling must request only its required transfer usage");

    auto combinedProfile = scalingOnlyProfile;
    combinedProfile.frame_generation_enabled = true;
    VkSwapchainCreateInfoKHR combinedCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = 3,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
    };
    const bool combinedPrivateTransport =
        applySwapchainCreateProvisioning(
            combinedProfile, 0, combinedCreate,
            true, false, true
        );
    expect(combinedPrivateTransport &&
            combinedCreate.minImageCount == 5 &&
            combinedCreate.presentMode == VK_PRESENT_MODE_FIFO_KHR,
        "A configured combined profile must reserve two generated outputs without a duplicate real-frame slot before the lower scaling relay arrives");
    const auto isolatedOrderedPresent = gamescopeScalingPresentContract(
        combinedCreate.presentMode, true, combinedPrivateTransport, true, true
    );
    expect(isolatedOrderedPresent.lowerPresentMode ==
            VK_PRESENT_MODE_MAILBOX_KHR &&
            isolatedOrderedPresent.compositorPresentMode == VK_PRESENT_MODE_FIFO_KHR,
        "The isolated bridge must let per-output Gamescope FIFO own ordering without a second lower FIFO wait");
    const auto unavailableMailboxPresent = gamescopeScalingPresentContract(
        combinedCreate.presentMode, true, combinedPrivateTransport, false, true
    );
    expect(unavailableMailboxPresent.lowerPresentMode == VK_PRESENT_MODE_FIFO_KHR &&
            !unavailableMailboxPresent.compositorPresentMode,
        "An unproven lower MAILBOX mode must retain the established FIFO fallback");
    const auto unknownRefreshPresent = gamescopeScalingPresentContract(
        combinedCreate.presentMode, true, combinedPrivateTransport, true, false
    );
    expect(unknownRefreshPresent.lowerPresentMode == VK_PRESENT_MODE_FIFO_KHR &&
            !unknownRefreshPresent.compositorPresentMode,
        "An unknown refresh clock must retain the lower FIFO fallback");
    const auto ordinaryOrderedPresent = gamescopeScalingPresentContract(
        combinedCreate.presentMode, false, combinedPrivateTransport, true, true
    );
    expect(ordinaryOrderedPresent.lowerPresentMode ==
            VK_PRESENT_MODE_FIFO_KHR &&
            !ordinaryOrderedPresent.compositorPresentMode,
        "An ordinary ordered surface must retain MAKO's lower FIFO owner");
    const auto scalingOnlyPresent = gamescopeScalingPresentContract(
        scalingOnlyCreate.presentMode, true, scalingOnlyPrivateTransport, true, true
    );
    expect(scalingOnlyPresent.lowerPresentMode ==
            VK_PRESENT_MODE_MAILBOX_KHR &&
            !scalingOnlyPresent.compositorPresentMode,
        "Scaling-only presentation must retain its existing lower present-mode owner");
    const auto mailboxOrderedPresent = gamescopeScalingPresentContract(
        combinedCreate.presentMode, false, combinedPrivateTransport, true, false, true
    );
    expect(mailboxOrderedPresent.lowerPresentMode ==
            VK_PRESENT_MODE_MAILBOX_KHR &&
            !mailboxOrderedPresent.compositorPresentMode,
        "Mailbox Presentation must replace ordered FIFO on an ordinary surface without a refresh clock");
    const auto mailboxBridgePresent = gamescopeScalingPresentContract(
        combinedCreate.presentMode, true, combinedPrivateTransport, true, true, true
    );
    expect(mailboxBridgePresent.lowerPresentMode ==
            VK_PRESENT_MODE_MAILBOX_KHR &&
            mailboxBridgePresent.compositorPresentMode ==
                VK_PRESENT_MODE_MAILBOX_KHR,
        "Mailbox Presentation must also release the bridge's per-output FIFO ordering");
    const auto unavailableMailboxPresentation = gamescopeScalingPresentContract(
        combinedCreate.presentMode, false, combinedPrivateTransport, false, true, true
    );
    expect(unavailableMailboxPresentation.lowerPresentMode ==
            VK_PRESENT_MODE_FIFO_KHR &&
            !unavailableMailboxPresentation.compositorPresentMode,
        "Mailbox Presentation must retain ordered FIFO when the driver does not advertise MAILBOX");
    const auto scalingOnlyMailboxPresentation = gamescopeScalingPresentContract(
        scalingOnlyCreate.presentMode, true, scalingOnlyPrivateTransport, true, true, true
    );
    expect(scalingOnlyMailboxPresentation.lowerPresentMode ==
            scalingOnlyCreate.presentMode &&
            !scalingOnlyMailboxPresentation.compositorPresentMode,
        "Mailbox Presentation must not change scaling-only presentation");
    expect(x11WindowPresentsOffscreen(2560, 1440, 1, 1),
        "A Wine client window inside a 1x1 top-level must be recognized as offscreen");
    for (const auto factor : {1.0F, 1.5F}) {
        expect(std::string_view(spatialScalingRuntimeInactiveReason(false, true, factor,
                SpatialScalingInactiveReason::OffscreenX11Window)) == "offscreen-x11-window",
            "An offscreen Wine window must report the surface restriction at every scaling factor");
    }
    expect(!x11WindowPresentsOffscreen(3840, 2160, 1920, 1080) &&
            !x11WindowPresentsOffscreen(2560, 1440, 1280, 720) &&
            !x11WindowPresentsOffscreen(2560, 1440, 2560, 2),
        "A window switching to fullscreen before its top-level is resized must keep frame generation");
    expect(!x11WindowPresentsOffscreen(3840, 2160, 3840, 2060),
        "A fullscreen window briefly clipped by a desktop panel must keep frame generation");
    expect(!x11WindowPresentsOffscreen(1, 1, 1, 1),
        "A 1x1 top-level window presenting to itself is not drawn offscreen");
    expect(!x11WindowPresentsOffscreen(2560, 1440, 2560, 1440),
        "A top-level window presenting to itself must keep frame generation");
    expect(!x11WindowPresentsOffscreen(2560, 1440, 2580, 1480),
        "A child window inside a larger top-level must keep frame generation");

    auto inactiveCombinedProfile = combinedProfile;
    inactiveCombinedProfile.scaling_method = ls::ScalingMethod::Native;
    inactiveCombinedProfile.scaling_factor = 1.0F;
    VkSwapchainCreateInfoKHR inactiveCombinedCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = 3,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
    };
    const bool inactiveCombinedPrivateTransport =
        applySwapchainCreateProvisioning(
            inactiveCombinedProfile, 0, inactiveCombinedCreate,
            true, false, true
        );
    expect(inactiveCombinedPrivateTransport &&
            inactiveCombinedCreate.minImageCount == 6 &&
            inactiveCombinedCreate.presentMode == VK_PRESENT_MODE_FIFO_KHR,
        "An enabled 1.0 scaler must preserve the ordered FG-only relief image");

    auto frameGenerationOnlyProfile = combinedProfile;
    frameGenerationOnlyProfile.scaling_enabled = false;
    VkSwapchainCreateInfoKHR frameGenerationOnlyCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = 3,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
    };
    const bool frameGenerationOnlyPrivateTransport =
        applySwapchainCreateProvisioning(
            frameGenerationOnlyProfile, 0, frameGenerationOnlyCreate,
            true, false, true
        );
    expect(frameGenerationOnlyPrivateTransport &&
            frameGenerationOnlyCreate.minImageCount == 6 &&
            frameGenerationOnlyCreate.presentMode == VK_PRESENT_MODE_FIFO_KHR,
        "Ordered FG-only must restore the release-3.0 three-image plus two-output plus one-relief contract");

    auto compatibleProfile = frameGenerationOnlyProfile;
    compatibleProfile.swapchain_image_count_compatibility = true;
    VkSwapchainCreateInfoKHR compatibleFrameGenerationOnlyCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = 3,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
    };
    const bool compatibleFrameGenerationOnlyTransport =
        applySwapchainCreateProvisioning(
            compatibleProfile, 0,
            compatibleFrameGenerationOnlyCreate,
            true, false, true
        );
    expect(compatibleFrameGenerationOnlyTransport &&
            compatibleFrameGenerationOnlyCreate.minImageCount == 3 &&
            compatibleFrameGenerationOnlyCreate.presentMode ==
                VK_PRESENT_MODE_FIFO_KHR &&
            (compatibleFrameGenerationOnlyCreate.imageUsage &
                (VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                 VK_IMAGE_USAGE_TRANSFER_DST_BIT)) ==
                (VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                 VK_IMAGE_USAGE_TRANSFER_DST_BIT),
        "Explicit startup compatibility must preserve an FG-only application's image count without removing ordered transport or transfer usage");

    const auto requestedImages = [](const ls::GameConf& settings,
            uint32_t minimum = 3, uint32_t maximum = 0, bool scalingActive = false) {
        VkSwapchainCreateInfoKHR info{
            .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
            .minImageCount = minimum,
            .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
        };
        expect(applySwapchainCreateProvisioning(
                settings, maximum, info, true, scalingActive, true) &&
                info.presentMode == VK_PRESENT_MODE_FIFO_KHR,
            "Image count selection must keep the ordered FIFO transport");
        return info.minImageCount;
    };
    auto extra = compatibleProfile;
    extra.extra_swapchain_image = true;
    expect(requestedImages(extra) == 4 && requestedImages(extra, 4) == 5 &&
            requestedImages(extra, 3, 3) == 3 &&
            requestedImages(extra, UINT32_MAX) == UINT32_MAX,
        "Extra Swapchain Image must add one to the game minimum within surface and integer limits");
    auto automatic = extra;
    automatic.swapchain_image_count_compatibility = false;
    expect(requestedImages(automatic) == frameGenerationOnlyCreate.minImageCount,
        "A hidden extra image preference must leave automatic provisioning unchanged");
    for (auto setting : {&ls::GameConf::adaptive, &ls::GameConf::scaling_enabled,
            &ls::GameConf::mailbox_presentation_compatibility}) {
        auto other = extra;
        other.*setting = true;
        expect(requestedImages(other) == 3,
            "Adaptive, scaling and Mailbox must keep the game minimum");
    }
    auto other = extra;
    other.partitioned_real_fps = 30;
    expect(requestedImages(other) == 3, "Partitioned must keep the game minimum");
    other = extra;
    other.multiplier = 3;
    expect(requestedImages(other) == 3, "Uncapped Fixed 3x must keep the game minimum");

    for (size_t multiplier = ls::GameConfLimits::minimumMultiplier;
            multiplier <= ls::GameConfLimits::maximumMultiplier; ++multiplier) {
        auto capped = extra;
        capped.multiplier = multiplier;
        capped.base_fps_cap = 45;
        expect(requestedImages(capped, 4) == 5 &&
                requestedImages(capped, 4, 4) == 4,
            "Capped Fixed must reserve just one optional image within the surface limit");
        capped.scaling_enabled = true;
        capped.scaling_method = ls::ScalingMethod::Native;
        expect(requestedImages(capped, 4, 0, true) == 5,
            "Capped Fixed Native Resolution must allow one extra ordered image");
        capped.base_fps_cap = 0;
        expect(requestedImages(capped, 4, 0, true) == 4,
            "Uncapped Native Resolution must keep the game minimum");
    }

    auto capped = extra;
    capped.multiplier = 3;
    capped.base_fps_cap = 45;
    for (auto setting : {&ls::GameConf::adaptive, &ls::GameConf::mailbox_presentation_compatibility,
            &ls::GameConf::extra_swapchain_image, &ls::GameConf::frame_generation_enabled}) {
        auto excluded = capped;
        excluded.*setting = !(excluded.*setting);
        expect(requestedImages(excluded, 4) == 4,
            "The real FPS cap must not bypass the Fixed mode, FIFO and opt-in requirements");
    }
    capped.partitioned_real_fps = 45;
    expect(requestedImages(capped, 4) == 4,
        "A second real FPS cap must not make Partitioned eligible");
    capped.partitioned_real_fps = 0;
    capped.scaling_enabled = true;
    capped.scaling_method = ls::ScalingMethod::Mako;
    expect(requestedImages(capped, 4, 0, true) == 4,
        "Capped Fixed must preserve the game minimum with MAKO Scaler");
    capped.scaling_method = ls::ScalingMethod::Native;
    capped.ultra_performance = true;
    expect(requestedImages(capped, 4, 0, true) == 4,
        "An effective scaler override must not qualify as Native Resolution");

    other = extra;
    other.frame_generation_enabled = false;
    expect(requestedImages(other) == 3, "Paused generation must keep the game minimum");

    VkSwapchainCreateInfoKHR compatibleCombinedCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = 3,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
    };
    expect(applySwapchainCreateProvisioning(
            extra, 0, compatibleCombinedCreate,
            true, true, true
        ) && compatibleCombinedCreate.minImageCount == 3 &&
            compatibleCombinedCreate.presentMode == VK_PRESENT_MODE_FIFO_KHR,
        "Explicit startup compatibility must preserve the same application image contract for combined FG and scaling");

    VkSwapchainCreateInfoKHR compatibleNonOrderedCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = 3,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
    };
    expect(!applySwapchainCreateProvisioning(
            extra, 0, compatibleNonOrderedCreate,
            true, false, false
        ) && compatibleNonOrderedCreate.minImageCount == 3 &&
            compatibleNonOrderedCreate.presentMode ==
                VK_PRESENT_MODE_MAILBOX_KHR,
        "Explicit startup compatibility must not invent ordered transport on a non-ordered path");

    VkSwapchainCreateInfoKHR directScalingCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = 3,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
    };
    static_cast<void>(applySwapchainCreateProvisioning(
        frameGenerationOnlyProfile, 0, directScalingCreate,
        false, true, false, true));
    expect((directScalingCreate.imageUsage & VK_IMAGE_USAGE_STORAGE_BIT) != 0,
        "A directly written scaled swapchain must request storage usage");
    VkSwapchainCreateInfoKHR directWithoutScalingCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = 3,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
    };
    static_cast<void>(applySwapchainCreateProvisioning(
        frameGenerationOnlyProfile, 0, directWithoutScalingCreate,
        true, false, false, true));
    expect((directWithoutScalingCreate.imageUsage & VK_IMAGE_USAGE_STORAGE_BIT) == 0,
        "Storage usage must never be added without active scaling");
    for (const auto method : {ls::ScalingMethod::Mako, ls::ScalingMethod::Ls1,
            ls::ScalingMethod::Ls1Performance}) {
        expect(directSpatialPresentationRequested(true, true, method, true, false),
            "Every reconstruction method must request direct presentation");
        expect(!directSpatialPresentationRequested(true, true, method, true, true),
            "A shader layer without storage-safe views must keep the copy path");
        expect(!directSpatialPresentationRequested(false, true, method, true, false) &&
                !directSpatialPresentationRequested(true, false, method, true, false),
            "Inactive scaling and MAKO's display resize must keep the copy path");
    }
    expect(!directSpatialPresentationRequested(true, true, ls::ScalingMethod::Native, true, false),
        "Native Resolution must keep transfer-only swapchain usage");
    const VkImageFormatProperties storageImageLimits{
        .maxExtent = {2560, 1600, 1},
        .maxMipLevels = 1,
        .maxArrayLayers = 1,
        .sampleCounts = VK_SAMPLE_COUNT_1_BIT,
    };
    expect(directSpatialPresentationImageSupported({2560, 1600}, storageImageLimits),
        "A presentation extent at the storage-image limit must retain direct output");
    for (const VkExtent2D extent : {VkExtent2D{2561, 1600}, {2560, 1601}, {0, 1600}, {2560, 0}})
        expect(!directSpatialPresentationImageSupported(extent, storageImageLimits),
            "Unsupported storage extents must keep transfer-only swapchain creation");
    for (const auto limit : {&VkImageFormatProperties::maxMipLevels,
            &VkImageFormatProperties::maxArrayLayers}) {
        auto unsupported = storageImageLimits;
        unsupported.*limit = 0;
        expect(!directSpatialPresentationImageSupported({2560, 1600}, unsupported),
            "Missing mip or layer support must keep the copy path");
    }
    auto unsupportedStorage = storageImageLimits;
    unsupportedStorage.maxExtent.depth = 0;
    expect(!directSpatialPresentationImageSupported({2560, 1600}, unsupportedStorage),
        "A 2D storage image still requires a supported depth of one");
    unsupportedStorage = storageImageLimits;
    unsupportedStorage.sampleCounts = VK_SAMPLE_COUNT_4_BIT;
    expect(!directSpatialPresentationImageSupported({2560, 1600}, unsupportedStorage),
        "Multisample-only storage support must not enable swapchain storage usage");
    // Native Resolution, including the bridge display resize, blits straight
    // into the swapchain only where the copy-back it replaces is lossless.
    for (const auto format : {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM})
        expect(directNativePresentationFormatCompatible(VK_FORMAT_R8G8B8A8_UNORM, format) &&
                !directNativePresentationFormatCompatible(VK_FORMAT_R16G16B16A16_SFLOAT, format),
            "8-bit UNORM swapchains must take the Native blit only from 8-bit working images");
    expect(directNativePresentationFormatCompatible(
                VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT) &&
            !directNativePresentationFormatCompatible(
                VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R16G16B16A16_SFLOAT),
        "Half-float swapchains must take the Native blit only from half-float working images");
    for (const auto format : {VK_FORMAT_A2B10G10R10_UNORM_PACK32,
            VK_FORMAT_A2R10G10B10_UNORM_PACK32, VK_FORMAT_B8G8R8A8_SRGB,
            VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_A8B8G8R8_UNORM_PACK32, VK_FORMAT_UNDEFINED})
        for (const auto working : {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R16G16B16A16_SFLOAT})
            expect(!directNativePresentationFormatCompatible(working, format),
                "Packed 10-bit, sRGB and unlisted swapchains must keep the Native copy-back, "
                "whose intermediate rounding a single blit would skip");
    expect(!directSpatialPresentationRequested(true, true, ls::ScalingMethod::Mako, false, false) &&
            directSpatialPresentationRequested(true, true, ls::ScalingMethod::Ls1, false, false),
        "An unusable FP16 request affects only MAKO Scaler, which then uses Native Resolution");
    for (const bool fp16 : {false, true}) {
        for (const auto format : {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM})
            expect(directSpatialPresentationFormat(format, fp16) &&
                    directSpatialPresentationFormatCompatible(VK_FORMAT_R8G8B8A8_UNORM, format, fp16) &&
                    !directSpatialPresentationFormatCompatible(VK_FORMAT_R16G16B16A16_SFLOAT, format, fp16),
                "8-bit UNORM swapchains must take the direct path only from 8-bit working images");
        expect(directSpatialPresentationFormatCompatible(
                    VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, fp16) &&
                !directSpatialPresentationFormatCompatible(
                    VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R16G16B16A16_SFLOAT, fp16),
            "Half-float swapchains must take the direct path only from half-float working images");
        for (const auto format : {VK_FORMAT_A2B10G10R10_UNORM_PACK32,
                VK_FORMAT_A2R10G10B10_UNORM_PACK32})
            expect(directSpatialPresentationFormatCompatible(
                        VK_FORMAT_R16G16B16A16_SFLOAT, format, fp16) == fp16 &&
                    !directSpatialPresentationFormatCompatible(
                        VK_FORMAT_R8G8B8A8_UNORM, format, fp16),
                "Packed 10-bit swapchains must take the direct path only with FP16 arithmetic, "
                "which already matches the half-float private output");
        for (const auto format : {VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_SRGB,
                VK_FORMAT_A8B8G8R8_UNORM_PACK32, VK_FORMAT_UNDEFINED})
            expect(!directSpatialPresentationFormat(format, fp16),
                "sRGB and unlisted swapchain formats must keep the copy-based path");
    }

    VkPhysicalDeviceMemoryBudgetPropertiesEXT imageCountPricingBudget{
        .sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT,
    };
    imageCountPricingBudget.heapBudget[0] = 7 * gibibyte;
    imageCountPricingBudget.heapUsage[0] = 5'947 * mebibyte;
    const auto imageCountPricingMemory = variablePresentationMemoryAdmission(
        eightGiB, &imageCountPricingBudget
    );
    const auto applicationMinimumPricing =
        variablePresentationResourceAdmission(
            imageCountPricingMemory, {1920, 1080},
            VK_FORMAT_B8G8R8A8_UNORM, 3, 2
        );
    const auto provisionedMinimumPricing =
        variablePresentationResourceAdmission(
            imageCountPricingMemory, {1920, 1080},
            VK_FORMAT_B8G8R8A8_UNORM, combinedCreate.minImageCount, 2
        );
    expect(applicationMinimumPricing.presentationBytesPerPixel == 20 &&
            provisionedMinimumPricing.presentationBytesPerPixel == 28 &&
            provisionedMinimumPricing.effectivePixelBudget <
                applicationMinimumPricing.effectivePixelBudget,
        "Scaling admission must price the exact five-image application-plus-generated WSI graph");
    expect(
        (provisionedMinimumPricing.presentationBytesPerPixel -
            applicationMinimumPricing.presentationBytesPerPixel) *
                minimumVariablePresentationPixels == 66'355'200,
        "The RE4 4K admission regression must charge two generated images without a duplicate real image");

    auto fiveXProfile = frameGenerationOnlyProfile;
    fiveXProfile.multiplier = 5;
    fiveXProfile.adaptive_max_multiplier = 5;
    VkSwapchainCreateInfoKHR fiveXCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = 2,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
    };
    static_cast<void>(applySwapchainCreateProvisioning(
        fiveXProfile, 0, fiveXCreate, true, false, true
    ));
    expect(fiveXCreate.minImageCount == 7,
        "Ordered FG-only must retain the release-3.0 FIFO relief image");

    VkSwapchainCreateInfoKHR applicationDominatedCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = 4,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
    };
    static_cast<void>(applySwapchainCreateProvisioning(
        frameGenerationOnlyProfile, 0, applicationDominatedCreate,
        true, false, true
    ));
    expect(applicationDominatedCreate.minImageCount == 7,
        "A larger FG-only application minimum must retain generated outputs and FIFO relief");

    VkSwapchainCreateInfoKHR nonOrderedFrameGenerationCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = 3,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
    };
    static_cast<void>(applySwapchainCreateProvisioning(
        frameGenerationOnlyProfile, 0, nonOrderedFrameGenerationCreate,
        true, false, false
    ));
    expect(nonOrderedFrameGenerationCreate.minImageCount == 5,
        "Non-ordered Frame Generation must not reserve ordered FIFO relief");

    VkSwapchainCreateInfoKHR boundedFiveXCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = 2,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
    };
    static_cast<void>(applySwapchainCreateProvisioning(
        fiveXProfile, 4, boundedFiveXCreate, true, false, true
    ));
    expect(boundedFiveXCreate.minImageCount == 4,
        "The surface maximum must still bound ordered-queue image provisioning");

    VkSwapchainCreateInfoKHR saturatedCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = std::numeric_limits<uint32_t>::max(),
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
    };
    static_cast<void>(applySwapchainCreateProvisioning(
        fiveXProfile, 0, saturatedCreate, true, false, true
    ));
    expect(saturatedCreate.minImageCount ==
            std::numeric_limits<uint32_t>::max(),
        "Generated-output provisioning must saturate instead of wrapping an extreme application minimum");

    expect(shouldRetrySwapchainWithApplicationMinimum(
            VK_ERROR_INITIALIZATION_FAILED, 3, 6),
        "An implementation rejection must retry an inflated minimum once");
    expect(shouldRetrySwapchainWithApplicationMinimum(
            VK_ERROR_OUT_OF_DEVICE_MEMORY, 3, 6),
        "A device-memory rejection must retry an inflated minimum once");
    expect(shouldRetrySwapchainWithApplicationMinimum(
            VK_ERROR_OUT_OF_HOST_MEMORY, 3, 6),
        "A host-memory rejection must retry an inflated minimum once");
    expect(generatedFrameCapacitySupportedByExistingSwapchain(3, 5) == 2,
        "A five-image swapchain must expose two outputs beyond a three-image application minimum");
    expect(generatedFrameCapacitySupportedByExistingSwapchain(3, 6) == 3,
        "A six-image swapchain must expose three outputs beyond a three-image application minimum");
    expect(generatedFrameCapacitySupportedByExistingSwapchain(3, 3) == 0,
        "An application-only pool must expose no generated-output headroom");
    expect(generatedFrameCapacitySupportedByExistingSwapchain(3, 2) == 0,
        "A malformed returned-image count must fail closed without unsigned underflow");
    expect(!shouldRetrySwapchainWithApplicationMinimum(
            VK_ERROR_SURFACE_LOST_KHR, 3, 6),
        "A lost surface must not be hidden by an image-count retry");
    expect(!shouldRetrySwapchainWithApplicationMinimum(
            VK_ERROR_INITIALIZATION_FAILED, 3, 3),
        "An unmodified minimum must not be retried identically");
    auto liveDisabledProfile = combinedProfile;
    liveDisabledProfile.frame_generation_enabled = false;
    VkSwapchainCreateInfoKHR retainedInteropCreate{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .minImageCount = 3,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .presentMode = VK_PRESENT_MODE_MAILBOX_KHR,
    };
    const bool retainedPrivateTransport =
        applySwapchainCreateProvisioning(
            liveDisabledProfile, 0, retainedInteropCreate,
            true, true, true
        );
    expect(retainedPrivateTransport &&
            retainedInteropCreate.minImageCount ==
                combinedCreate.minImageCount &&
            retainedInteropCreate.presentMode == VK_PRESENT_MODE_FIFO_KHR,
        "An FG-provisioned device must retain live re-enable resources through an off-state recreation");
}
