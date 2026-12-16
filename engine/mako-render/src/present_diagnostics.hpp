/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "adaptive_scheduler.hpp"
#include "bridge_present_timing.hpp"

#include <algorithm>
#include <chrono>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include <vulkan/vulkan_core.h>

namespace mako::layer::present_diagnostics {

    using Clock = std::chrono::steady_clock;

    [[nodiscard]] uint64_t allocateContextId();
    /// Return the process-start diagnostic policy shared by all layer paths.
    [[nodiscard]] bool enabled();
    /// Return the process-start slow-operation threshold in milliseconds.
    [[nodiscard]] double thresholdMilliseconds();
    [[nodiscard]] Clock::time_point start();

    struct SteamOverlayLibraries {
        bool hookLoaded{};
        bool vulkanLoaded{};
    };
    /// Inspect loaded ELF names once at diagnostic process identification.
    /// This neither loads libraries nor reads /proc or the environment.
    [[nodiscard]] SteamOverlayLibraries steamOverlayLibraries();
    /// Whether a shared object with this exact file name is mapped now.
    [[nodiscard]] bool sharedLibraryLoaded(std::string_view fileName);

    /// Fixed-size private-present CPU windows, including healthy sub-threshold
    /// work. Index order is total, fence, schedule, copy, acquire, generated
    /// submit, generated present, original present, unattributed.
    class PresentPhaseTiming {
    public:
        struct Window {
            size_t calls{};
            std::array<BridgePresentTiming::Samples, 9> phases;
        };
        std::optional<Window> observe(uint64_t context, Clock::time_point finished,
                const std::array<double, 9>& milliseconds) {
            if (!started || context != owner) {
                owner = context;
                started = finished;
                window = {};
            }
            ++window.calls;
            for (size_t index = 0; index < milliseconds.size(); ++index)
                window.phases[index].add(milliseconds[index]);
            if (finished - *started < std::chrono::seconds(1))
                return {};
            const auto completed = window;
            window = {};
            started = finished;
            return completed;
        }
    private:
        uint64_t owner{};
        std::optional<Clock::time_point> started;
        Window window;
    };
    void recordPresentPhaseTiming(uint64_t context, size_t frame, size_t sequence,
        Clock::time_point finished, const std::array<double, 9>& milliseconds) noexcept;

    void logBridgeTiming(uint64_t bridgeId, VkSwapchainKHR swapchain,
        const BridgePresentTiming::Window& window,
        size_t outstanding, uint64_t refreshCycleNs,
        uint32_t timingVersion = 1, uint64_t refreshIntervalNs = 0);

    /// Opt-in per-output bridge records for pacing investigations. Requires
    /// present diagnostics plus MAKO_PRESENT_DIAGNOSTICS_BRIDGE_FRAMES=1.
    [[nodiscard]] bool bridgeFramesEnabled();
    void logBridgeFrame(uint64_t bridgeId, uint32_t timingVersion,
        const BridgePresentTiming::Frame& frame);

    enum class PresentWaitApi { Khr, Khr2 };

    enum class ApplicationFrameApi { AcquireKhr, AcquireKhr2, Present };

    /// Bounded CPU observations at the application's layer entrypoints. These
    /// include intentional pacing, unlike the private-work present timer.
    /// A stream owns one caller/swapchain pair; switching drops its old window.
    class ApplicationFrameTiming {
    public:
        struct Window {
            size_t calls{};
            size_t successful{};
            size_t timeouts{};
            size_t notReady{};
            size_t errors{};
            size_t polls{};
            BridgePresentTiming::Samples entryInterval;
            BridgePresentTiming::Samples duration;
            BridgePresentTiming::Samples configurationUpdate;
        };

        [[nodiscard]] std::optional<Window> observe(uintptr_t caller,
                VkSwapchainKHR swapchain, Clock::time_point started,
                Clock::time_point finished, std::optional<VkResult> result,
                std::optional<uint64_t> timeout,
                std::optional<Clock::duration> configurationUpdate = {}) {
            if (!windowStarted || caller != lastCaller || swapchain != lastSwapchain) {
                windowStarted = started;
                previousEntry.reset();
                lastCaller = caller;
                lastSwapchain = swapchain;
                window = {};
            }
            if (previousEntry)
                window.entryInterval.add(milliseconds(started - *previousEntry));
            previousEntry = started;
            ++window.calls;
            if (result) {
                window.successful += *result == VK_SUCCESS || *result == VK_SUBOPTIMAL_KHR;
                window.timeouts += *result == VK_TIMEOUT;
                window.notReady += *result == VK_NOT_READY;
                window.errors += *result < 0;
            }
            window.polls += timeout && *timeout == 0;
            window.duration.add(milliseconds(finished - started));
            if (configurationUpdate)
                window.configurationUpdate.add(milliseconds(*configurationUpdate));
            if (finished - *windowStarted < std::chrono::seconds(1))
                return std::nullopt;
            windowStarted = finished;
            const auto completed = window;
            window = {};
            return completed;
        }
    private:
        static double milliseconds(Clock::duration value) {
            return std::chrono::duration<double, std::milli>(value).count();
        }
        std::optional<Clock::time_point> windowStarted;
        std::optional<Clock::time_point> previousEntry;
        uintptr_t lastCaller{};
        VkSwapchainKHR lastSwapchain{};
        Window window;
    };

    void recordApplicationFrameTiming(ApplicationFrameApi api, uintptr_t caller,
        VkSwapchainKHR swapchain, Clock::time_point started, Clock::time_point finished,
        std::optional<VkResult> result = {}, std::optional<uint64_t> timeout = {},
        std::optional<Clock::duration> configurationUpdate = {});

    template<typename Acquire>
    VkResult observeApplicationAcquire(VkDevice device, VkSwapchainKHR swapchain,
            ApplicationFrameApi api, uint64_t timeout, Acquire&& acquire) {
        if (!enabled())
            return acquire();
        const auto started = Clock::now();
        const auto result = acquire();
        const auto finished = Clock::now();
        try {
            recordApplicationFrameTiming(api, reinterpret_cast<uintptr_t>(device),
                swapchain, started, finished, result, timeout);
        } catch (...) {
            // Observing a completed acquire cannot change its returned result.
        }
        return result;
    }

    class ApplicationPresentScope {
    public:
        ApplicationPresentScope(VkQueue queue, VkSwapchainKHR swapchain);
        ~ApplicationPresentScope();
        ApplicationPresentScope(const ApplicationPresentScope&) = delete;
        ApplicationPresentScope& operator=(const ApplicationPresentScope&) = delete;
        void configurationUpdateStarted();
        void configurationUpdateFinished();
    private:
        bool active;
        uintptr_t caller;
        VkSwapchainKHR swapchain;
        Clock::time_point started{};
        Clock::time_point updateStarted{};
        std::optional<Clock::duration> updateDuration;
    };

    struct ApplicationPresentMode {
        int64_t mode{-1};
        bool dynamic{};
        bool operator==(const ApplicationPresentMode&) const = default;
    };

    [[nodiscard]] inline ApplicationPresentMode applicationPresentMode(
            VkPresentModeKHR createdMode, const void* chain) {
        while (chain) {
            // Read the shared Vulkan header without aliasing different pNext types.
            VkBaseInStructure header;
            std::memcpy(&header, chain, sizeof(header));
            if (header.sType == VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODE_INFO_EXT) {
                const auto* modes = static_cast<const VkSwapchainPresentModeInfoEXT*>(chain);
                // A multi-swapchain call has no per-context index here. Leave
                // it explicitly unknown rather than attributing index zero.
                return {modes->swapchainCount == 1 && modes->pPresentModes
                    ? static_cast<int64_t>(*modes->pPresentModes) : -1, true};
            }
            chain = header.pNext;
        }
        return {static_cast<int64_t>(createdMode), false};
    }

    /// One bounded stream per calling thread. Switching device, swapchain or
    /// API drops an incomplete window instead of joining unrelated lifetimes.
    /// These observations never authorize completion or change a timeout.
    class ApplicationPresentWait {
    public:
        struct Failure {
            VkResult result;
            uint64_t presentId;
            uint64_t timeout;
            double durationMs;
        };
        struct Window {
            size_t calls{};
            size_t successful{};
            size_t timeouts{};
            size_t errors{};
            size_t polls{};
            uint64_t firstPresentId{};
            uint64_t lastPresentId{};
            std::optional<Failure> firstFailure;
            BridgePresentTiming::Samples duration;
        };

        [[nodiscard]] std::optional<Window> observe(VkDevice device,
                VkSwapchainKHR swapchain, PresentWaitApi api,
                uint64_t presentId, uint64_t timeout, VkResult result,
                Clock::time_point started, Clock::time_point finished) {
            if (!windowStarted || device != lastDevice ||
                    swapchain != lastSwapchain || api != lastApi) {
                windowStarted = started;
                lastDevice = device;
                lastSwapchain = swapchain;
                lastApi = api;
                window = {};
            }
            if (!window.calls)
                window.firstPresentId = presentId;
            ++window.calls;
            window.successful += result == VK_SUCCESS;
            window.timeouts += result == VK_TIMEOUT;
            window.errors += result < 0;
            window.polls += timeout == 0;
            window.lastPresentId = presentId;
            window.duration.add(std::chrono::duration<double, std::milli>(
                finished - started).count());
            if ((result == VK_TIMEOUT || result < 0) && !window.firstFailure)
                window.firstFailure = Failure{result, presentId, timeout,
                    std::chrono::duration<double, std::milli>(finished - started).count()};
            if (finished - *windowStarted < std::chrono::seconds(1))
                return std::nullopt;
            windowStarted = finished;
            const auto completed = window;
            window = {};
            return completed;
        }
    private:
        std::optional<Clock::time_point> windowStarted;
        VkDevice lastDevice{};
        VkSwapchainKHR lastSwapchain{};
        PresentWaitApi lastApi{};
        Window window;
    };

    void recordApplicationPresentWait(VkDevice device, VkSwapchainKHR swapchain,
        PresentWaitApi api, uint64_t presentId, uint64_t timeout, VkResult result,
        Clock::time_point started, Clock::time_point finished);

    enum class ApplicationSwapchainCall { Acquire, Present };

    /// Where a result returned to the application came from. Origins shared
    /// with `swapchain-recreation-observed` keep its `source` names.
    enum class ApplicationSignalOrigin {
        UpstreamOrDriver,
        SurfaceBridge,
        GuardedLiveProfileRequest,
        SpatialScalingAdmissionRetry,
        TransitionScopedAcquireTimeout,
        LayerError,
    };

    /// Why an application replaced its swapchain. Each handle counts the
    /// acquire and present calls MAKO returned and keeps the first SUBOPTIMAL
    /// or error result among them. A destroyed handle that never received one
    /// was replaced for a reason above MAKO: the application, its translation
    /// layer, or Wine. Created handles reset any record of a reused value.
    class ApplicationSwapchainLifetimes {
    public:
        struct Signal {
            ApplicationSwapchainCall call;
            VkResult result;
            ApplicationSignalOrigin origin;
            /// Presents returned before the signalling call.
            uint64_t afterPresents;
        };
        struct Lifetime {
            /// Creation when observed, otherwise the first observed call.
            Clock::time_point started;
            uint64_t context{};
            uint64_t acquires{};
            uint64_t presents{};
            uint64_t signals{};
            std::optional<Signal> firstSignal;
        };
        /// Handles leaked by a failed creation or a skipped destroy hook must
        /// not grow the table for a whole session.
        static constexpr size_t capacity = 64;

        [[nodiscard]] static constexpr bool isSignal(VkResult result) noexcept {
            return result == VK_SUBOPTIMAL_KHR || result < 0;
        }

        void created(VkSwapchainKHR swapchain, Clock::time_point now) {
            this->lifetimes.erase(swapchain);
            this->makeRoom();
            this->lifetimes.emplace(swapchain, Lifetime{.started = now});
        }

        void observe(VkSwapchainKHR swapchain, ApplicationSwapchainCall call,
                VkResult result, ApplicationSignalOrigin origin,
                uint64_t context, Clock::time_point now) {
            auto found = this->lifetimes.find(swapchain);
            if (found == this->lifetimes.end()) {
                this->makeRoom();
                found = this->lifetimes.emplace(
                    swapchain, Lifetime{.started = now}).first;
            }
            auto& lifetime = found->second;
            if (context)
                lifetime.context = context;
            if (isSignal(result)) {
                ++lifetime.signals;
                if (!lifetime.firstSignal)
                    lifetime.firstSignal = Signal{call, result, origin, lifetime.presents};
            }
            if (call == ApplicationSwapchainCall::Present)
                ++lifetime.presents;
            else
                ++lifetime.acquires;
        }

        [[nodiscard]] std::optional<Lifetime> destroyed(VkSwapchainKHR swapchain) {
            const auto found = this->lifetimes.find(swapchain);
            if (found == this->lifetimes.end())
                return std::nullopt;
            const auto lifetime = found->second;
            this->lifetimes.erase(found);
            return lifetime;
        }

        [[nodiscard]] size_t size() const noexcept { return this->lifetimes.size(); }
    private:
        void makeRoom() {
            if (this->lifetimes.size() < capacity)
                return;
            this->lifetimes.erase(std::ranges::min_element(this->lifetimes, {},
                [](const auto& entry) { return entry.second.started; }));
        }
        std::unordered_map<VkSwapchainKHR, Lifetime> lifetimes;
    };

    /// Destroy-record fields for one handle, each preceded by a space.
    [[nodiscard]] std::string applicationSwapchainLifetimeFields(
        const std::optional<ApplicationSwapchainLifetimes::Lifetime>& lifetime,
        Clock::time_point now);

    /// These record only while present diagnostics are enabled.
    void recordApplicationSwapchainCreated(VkSwapchainKHR swapchain) noexcept;
    void recordApplicationSwapchainResult(VkSwapchainKHR swapchain,
        ApplicationSwapchainCall call, VkResult result,
        ApplicationSignalOrigin origin, uint64_t context = 0) noexcept;
    /// Emit `swapchain-destroy-observed` with the handle's lifetime fields.
    void recordApplicationSwapchainDestroyed(std::string_view role,
        VkSwapchainKHR swapchain, VkSurfaceKHR surface,
        bool allocationCallbacks) noexcept;

    template<typename Wait>
    VkResult observeApplicationPresentWait(VkDevice device, VkSwapchainKHR swapchain,
            PresentWaitApi api, uint64_t presentId, uint64_t timeout, Wait&& wait) {
        if (!enabled())
            return wait();
        const auto started = Clock::now();
        const auto result = wait();
        const auto finished = Clock::now();
        recordApplicationPresentWait(device, swapchain, api, presentId, timeout,
            result, started, finished);
        return result;
    }

    class ContextScope {
    public:
        explicit ContextScope(uint64_t contextId);
        ~ContextScope();

        ContextScope(const ContextScope&) = delete;
        ContextScope& operator=(const ContextScope&) = delete;
    private:
        uint64_t previousContextId;
    };

    void logSlowOperation(std::string_view operation,
        size_t frameIndex, size_t sequenceIndex,
        Clock::time_point started,
        std::optional<VkResult> result = std::nullopt,
        std::optional<size_t> passIndex = std::nullopt,
        std::optional<uint32_t> imageIndex = std::nullopt);

    void logPresentFallback(size_t frameIndex, size_t sequenceIndex,
        size_t passIndex, size_t skippedFrames, uint64_t timelineValue,
        std::string_view acquireMode, std::string_view backendWork);

    void logHistoryWarmup(size_t frameIndex, size_t sequenceIndex,
        size_t remainingFrames, bool recovery,
        std::optional<uint32_t> acquiredImage);

    [[nodiscard]] AdaptiveSchedulerDiagnostics& adaptiveScheduler();

}
