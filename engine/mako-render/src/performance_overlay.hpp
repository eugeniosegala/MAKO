/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "mako-backend/mako.hpp"
#include "mako-common/configuration/config.hpp"
#include "mako-common/configuration/profile_metadata.hpp"
#include "mako-common/vulkan/buffer.hpp"
#include "mako-common/vulkan/command_buffer.hpp"
#include "mako-common/vulkan/descriptor_pool.hpp"
#include "mako-common/vulkan/descriptor_set.hpp"
#include "mako-common/vulkan/fence.hpp"
#include "mako-common/vulkan/image.hpp"
#include "mako-common/vulkan/semaphore.hpp"
#include "mako-common/vulkan/shader.hpp"
#include "mako-common/vulkan/vulkan.hpp"
#include "nvidia_telemetry.hpp"
#include "runtime_health.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <vulkan/vulkan_core.h>

namespace mako::layer {

    /// What Adaptive is doing now, condensed from the scheduler's phase.
    enum class OverlayAdaptiveActivity : uint8_t {
        Starting, WarmingUp, Settling, Recovering, Measuring, CoolingDown,
        Testing, EvenCadence, Active, NativeCheck, Native,
    };

    /// The owner of the real-frame cap applied to the latest game frame.
    /// The camera view MAKO FG reports its latest frames used.
    enum class OverlayCameraView : uint8_t { Unknown, ThirdPerson, FirstPerson };

    enum class OverlayCapSource : uint8_t {
        None, BaseFpsCap, Steady, RealFramePriority, SmoothCadence, ZinkPacing, GpuHeadroom, Partitioned,
    };

    /// Present-thread facts copied a few times per second. The overlay worker
    /// owns every string format, so publishing never formats text on the
    /// present thread.
    struct PerformanceOverlayStatus {
        /// The TOML profile name; the panel shows its friendly label.
        std::string profileName;
        bool frameGenerationProvisioned{false};
        bool frameGenerationEnabled{false};
        bool frameGenerationActive{false};
        bool frameGenerationPaused{false};
        std::optional<std::string_view> frameGenerationUnavailable;
        ls::FrameGenerationModel model{ls::FrameGenerationModel::MakoFg};
        ls::MakoFgMode makoFgMode{ls::MakoFgMode::Balanced};
        bool lighterModel{false};
        bool ultraPerformance{false};
        float flowScale{1.0F};
        // Present only when MAKO FG's resolution rule opens the context at a
        // lower Flow Scale than the profile's.
        std::optional<float> appliedFlowScale;
        bool adaptive{false};
        bool adaptiveSteady{false};
        bool smoothCadence{false};
        ls::AdaptiveFractionalRealFramePriority realFramePriority{
            ls::AdaptiveFractionalRealFramePriority::Auto};
        bool targetFollowsRefresh{false};
        bool cadenceRecovery{false};
        // Launch-time Anti-Lag, labelled "no effect" outside DXVK and
        // VKD3D-Proton games.
        std::optional<std::string_view> antiLag;
        size_t multiplier{2};
        /// Partitioned's real FPS outside Adaptive; zero for Fixed.
        uint32_t partitionedRealFps{0};
        /// The view MAKO FG reports, whether it detected it, and the profile's Camera View for a program that
        /// reports none. Only the Rectangle panel shows it.
        OverlayCameraView cameraView{OverlayCameraView::Unknown};
        bool cameraViewDetected{false};
        ls::FgCameraView cameraViewSetting{ls::FgCameraView::Automatic};
        uint32_t targetFps{0};
        size_t adaptiveMaxMultiplier{0};
        std::optional<OverlayAdaptiveActivity> adaptiveActivity;
        size_t adaptiveCeiling{0};
        double liveCapFps{0.0};
        OverlayCapSource liveCapSource{OverlayCapSource::None};
        uint32_t gpuHeadroomPercent{0};
        bool gpuHeadroomLimiting{false};
        // A saved model that could not start, or that waits for a restart.
        std::optional<ls::FrameGenerationModel> modelFallbackFrom;
        std::optional<ls::FrameGenerationModel> modelPending;
        bool restartPending{false};
        bool recreationPending{false};
        // The Fixed multiplier or Adaptive ceiling that waits for a game
        // swapchain with room for it, usually after a game restart.
        std::optional<size_t> pendingMultiplier;
        bool pendingAdaptive{false};
        bool scalingEnabled{false};
        bool scalingActive{false};
        ls::ScalingMethod scalingMethod{ls::ScalingMethod::Native};
        double scalingFactor{1.0};
        VkExtent2D sourceExtent{};
        VkExtent2D outputExtent{};
        std::optional<std::string_view> scalingInactiveReason;
        // Whether one of MAKO's launchers started the game, which decides how a
        // process-wide scaling refusal is explained.
        bool makoLaunch{true};
        std::optional<ls::ScalingMethod> scalingFallbackFrom;
        std::string scalingFallbackReason;
        // SMAA before MAKO Scaler, or why saved anti-aliasing is not running.
        bool scalingAntiAliasing{false};
        std::string scalingAntiAliasingInactiveReason;
        // Saved factor when display or memory limits lower the active one.
        std::optional<double> scalingRequestedFactor;
        bool scalingLimitedByMemory{false};
        std::optional<uint32_t> refreshHz;
        bool gamescope{false};
        bool variableRefresh{false};
        VkPresentModeKHR presentMode{VK_PRESENT_MODE_FIFO_KHR};
        backend::FrameEncoding encoding{backend::FrameEncoding::Sdr8};
    };

    namespace overlay_detail {

        enum class Tone : uint8_t {
            Label, Value, Muted, Accent, Elevated, Warning, Real, Output, Gpu, Memory, Cpu,
        };

        struct TextRun {
            std::string text;
            Tone tone{Tone::Value};
        };

        enum class BarGroup : uint8_t { Frames, Timing, Generation, Effects, Gpu, Memory, Cpu, Display, Count };
        enum class BarPriority : uint8_t { Core, Primary, Detail };

        struct Line {
            enum class Kind : uint8_t { Header, Text, Graph };
            Kind kind{Kind::Text};
            std::string label;
            std::vector<TextRun> runs;
            Tone labelTone{Tone::Label};
            std::string compactText{}; // Standalone reading for a narrow bar.
            BarGroup barGroup{BarGroup::Frames};
            BarPriority barPriority{BarPriority::Core};
        };

        /// Worker-side measurements from frame history and bounded sysfs reads.
        struct Metrics {
            double outputFps{0.0};
            double realFps{0.0};
            double generatedFps{0.0};
            // Generated frames the active policy asked for but did not present.
            double skippedFps{0.0};
            std::optional<double> realFrameMs;
            std::optional<double> realMaxMs;
            std::optional<double> outputFrameMs;
            std::optional<uint64_t> gpuBusyPercent;
            std::optional<uint64_t> gpuFrequencyHz;
            std::optional<int64_t> gpuTemperatureMc;
            std::optional<uint64_t> gpuPowerUw;
            std::optional<uint64_t> vramUsedBytes;
            std::optional<uint64_t> vramTotalBytes;
            std::optional<uint64_t> gttUsedBytes;
            std::optional<uint64_t> gttTotalBytes;
            std::optional<double> cpuPercent;
            std::optional<double> busiestCorePercent;
            // CPU ticks were read once; load needs a second sample.
            bool cpuMeasuring{false};
            bool shadersRequested{false};
            bool shadersLoaded{false};
            std::vector<std::string> shaderLabels;
        };

        /// Columns of monospaced text inside the panel, including the label.
        inline constexpr size_t columns = 46;
        inline constexpr size_t labelColumns = 10;
        inline constexpr size_t graphRows = 3;

        /// Format the panel rows. Values longer than the available columns
        /// are shortened with an ellipsis by the renderer.
        [[nodiscard]] std::vector<Line> overlayLines(
            const PerformanceOverlayStatus& status, const Metrics& metrics,
            ls::OverlayStyle style = ls::OverlayStyle::Rectangle);

        /// Frame statistics over one trailing window of steady-clock
        /// nanoseconds. Output timestamps carry the generated flag in bit 0;
        /// skipped events carry their frame count in the low byte.
        struct FrameWindow {
            double realFps{0.0};
            double outputFps{0.0};
            double generatedFps{0.0};
            double skippedFps{0.0};
            std::optional<double> realFrameMs;
            std::optional<double> realMaxMs;
            std::optional<double> outputFrameMs;
        };
        [[nodiscard]] FrameWindow frameWindow(std::span<const uint64_t> realFrames,
            std::span<const uint64_t> outputFrames, std::span<const uint64_t> skippedFrames,
            uint64_t now, uint64_t window);
        [[nodiscard]] uint64_t skippedEvent(uint64_t nanoseconds, size_t count) noexcept;

        /// Per-column frame durations for a time-based graph. Each column
        /// holds the longest interval overlapping it; zero means no data.
        [[nodiscard]] std::vector<float> frameGraph(std::span<const uint64_t> frames,
            uint64_t now, uint64_t window, size_t width);

        /// Embedded face for the presentation height and panel size: Large
        /// follows the height in 14, 19, 24 and 32 px steps; Medium and Small
        /// take the face nearest 75% and 50% of Large.
        [[nodiscard]] size_t faceForExtent(VkExtent2D extent, ls::OverlaySize size) noexcept;

        struct PanelGeometry {
            struct BarField {
                size_t line;
                uint32_t x;
                uint32_t width;
                bool compact;
            };
            ls::OverlayStyle style{ls::OverlayStyle::Rectangle};
            uint32_t padding{0};
            uint32_t width{0};
            uint32_t height{0};
            uint32_t graphWidth{0}; // Includes both graph borders.
            std::vector<BarField> barFields;

            [[nodiscard]] uint32_t graphSamples() const noexcept {
                return graphWidth > 2 ? graphWidth - 2 : 0;
            }
        };
        [[nodiscard]] PanelGeometry panelGeometry(size_t face, std::span<const Line> lines,
            ls::OverlayStyle style = ls::OverlayStyle::Rectangle, uint32_t availableWidth = 0);

        /// Top-left texel of the panel and the part that fits the image.
        struct Placement {
            VkOffset2D offset{};
            VkExtent2D extent{};
        };
        [[nodiscard]] Placement panelPlacement(ls::OverlayPosition position,
            VkExtent2D image, VkExtent2D panel) noexcept;

        [[nodiscard]] Placement barPlacement(ls::OverlayBarPosition edge, VkExtent2D image,
            VkExtent2D bar) noexcept;

        /// Texel layout and transfer function selected from the actual lower
        /// format and MAKO's classified colour pipeline. Unknown formats keep
        /// the overlay hidden instead of writing misinterpreted pixels.
        struct TexelFormat {
            enum class Layout : uint8_t { Rgba8, Bgra8, A2B10G10R10, A2R10G10B10, Rgba16f };
            enum class Transfer : uint8_t { Srgb, LinearScRgb, Pq };
            Layout layout{Layout::Rgba8};
            Transfer transfer{Transfer::Srgb};
            uint32_t bytesPerTexel{4};
        };
        [[nodiscard]] std::optional<TexelFormat> texelFormat(
            VkFormat format, backend::FrameEncoding encoding) noexcept;
        /// Encode one sRGB colour (0xRRGGBB) with opaque alpha.
        void encodeTexel(const TexelFormat& format, uint32_t srgb, std::byte* texel) noexcept;

        /// Opaque CPU raster of the complete panel in nonlinear sRGB.
        class Canvas {
        public:
            Canvas(uint32_t width, uint32_t height, uint32_t background);
            [[nodiscard]] uint32_t width() const noexcept { return this->canvasWidth; }
            [[nodiscard]] uint32_t height() const noexcept { return this->canvasHeight; }
            [[nodiscard]] uint32_t pixel(uint32_t x, uint32_t y) const noexcept;
            void fill(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t colour) noexcept;
            /// Draw opaque UTF-8 text at a cell origin; unknown code points
            /// draw '?'. Returns the number of cells written.
            size_t text(size_t face, int32_t x, int32_t y, std::string_view text,
                uint32_t colour, size_t maxCells) noexcept;
            [[nodiscard]] std::span<const uint32_t> pixels() const noexcept { return this->data; }
        private:
            void blend(int32_t x, int32_t y, uint32_t colour, uint32_t coverage) noexcept;
            uint32_t canvasWidth;
            uint32_t canvasHeight;
            std::vector<uint32_t> data;
        };

        /// Draw the complete panel for the given rows and real-frame graph.
        [[nodiscard]] Canvas renderPanel(const PanelGeometry& geometry, size_t face, const std::vector<Line>& lines,
            std::span<const float> realGraph);

        /// Code points in a UTF-8 string, for column budgeting.
        [[nodiscard]] size_t utf8Length(std::string_view text) noexcept;

    }

    /// Lock-free single-writer timestamp history read by the overlay worker.
    class OverlayFrameHistory {
    public:
        static constexpr size_t capacity = 4096;
        void push(uint64_t value) noexcept;
        /// Forget earlier frames; only valid while no reader is running.
        void clear() noexcept { this->head.store(0, std::memory_order_release); }
        /// Copy the newest entries, oldest first, into `out` (cleared first).
        void snapshot(std::vector<uint64_t>& out) const;
    private:
        std::array<std::atomic<uint64_t>, capacity> entries{};
        std::atomic<uint64_t> head{0};
    };

    /// Opt-in MAKO Overlay for one game-owned swapchain. A worker formats,
    /// rasterizes and encodes the panel about ten times per second. The present
    /// thread only stamps frame times and, for each lower present, records a
    /// buffer-to-image copy that waits for the frame's semaphores and signals
    /// a per-image semaphore for the present. Turning the overlay off stops
    /// the worker and per-frame work; staging memory is released once no
    /// submitted copy can still read it.
    class PerformanceOverlay {
    public:
        struct Target {
            std::span<const VkImage> images;
            VkFormat format{VK_FORMAT_UNDEFINED};
            VkExtent2D extent{};
            backend::FrameEncoding encoding{backend::FrameEncoding::Sdr8};
            present_diagnostics::RuntimeHealthPaths telemetryPaths;
            // Whether the vkBasalt shader library is mapped into this process.
            bool shaderLayerLoaded{false};
            // MAKO Decky's profile-metadata.json beside conf.toml, if any.
            std::filesystem::path profileMetadataPath;
            // Presented images also allow transfer reads, which a translucent
            // panel needs to blend with the game's pixels.
            bool imagesReadable{false};
        };

        /// Returns null and logs once when the image format cannot be encoded.
        [[nodiscard]] static std::unique_ptr<PerformanceOverlay> create(
            const vk::Vulkan& vk, const Target& target);
        ~PerformanceOverlay();
        PerformanceOverlay(const PerformanceOverlay&) = delete;
        PerformanceOverlay& operator=(const PerformanceOverlay&) = delete;

        /// Start or stop the worker. Stopping retains Vulkan objects whose
        /// submitted copies may still be referenced by a queued present.
        void setActive(bool active);
        [[nodiscard]] bool active() const noexcept { return this->running; }
        void setLayout(ls::OverlayStyle style, ls::OverlayPosition position, ls::OverlayBarPosition barPosition) noexcept {
            this->style.store(style, std::memory_order_relaxed);
            this->rectanglePosition = position;
            this->barPosition = barPosition;
        }
        void setSize(ls::OverlaySize size) noexcept {
            this->size.store(static_cast<uint8_t>(size), std::memory_order_relaxed);
        }
        /// Panel opacity in percent. Below 100 the panel is blended on
        /// the GPU when the images, queue and formats allow it; otherwise the
        /// panel stays opaque.
        void setOpacity(uint32_t percent) noexcept {
            this->opacity.store(static_cast<uint8_t>(std::min<uint32_t>(percent, 100)),
                std::memory_order_relaxed);
        }

        void observeApplicationFrame(std::chrono::steady_clock::time_point now) noexcept;
        /// Generated frames the active policy requested for a real frame but
        /// did not present (refresh budget, admission, timeout or recovery).
        void observeSkippedGeneratedFrames(size_t count) noexcept;
        void publishStatus(PerformanceOverlayStatus status);

        /// Record one copy, or for a translucent panel a copy-out, blend and
        /// copy-back, for the image about to be presented. Returns the
        /// semaphore the present must wait on instead of `waits`, or null to
        /// present unchanged (no panel yet, busy image slot, or failure).
        /// Never throws: a failure costs only the panel on that frame.
        [[nodiscard]] VkSemaphore prepare(const vk::Vulkan& vk, VkQueue queue,
            uint32_t imageIndex, std::span<const VkSemaphore> waits, bool generated) noexcept;

        /// While inactive, release staging buffers and blend resources whose
        /// copies completed.
        void releaseIdleMemory(const vk::Vulkan& vk) noexcept;
        [[nodiscard]] bool holdsMemory() const noexcept {
            return this->staging[0].buffer || this->staging[1].buffer ||
                this->blend.images || !this->blend.retired.empty();
        }

    private:
        PerformanceOverlay(const vk::Vulkan& vk, const Target& target,
            overlay_detail::TexelFormat texelFormat);
        void run(std::stop_token stop);
        void stopWorker();
        void sampleTelemetry(std::chrono::steady_clock::time_point now);
        void renderOnce(std::chrono::steady_clock::time_point now);
        /// Whether the submission with this serial on this slot, and every
        /// earlier one on the queue, has completed. Serial 0 never submitted.
        [[nodiscard]] bool submissionDone(const vk::Vulkan& vk, size_t slot, uint64_t serial) const;
        [[nodiscard]] bool stagingIdle(const vk::Vulkan& vk, size_t index) const;
        [[nodiscard]] bool slotsIdle(const vk::Vulkan& vk) const;
        /// Worker: build the blend pipeline once, off the present thread.
        /// Returns whether it is ready; a failure turns blending off.
        bool prepareBlendPipeline() noexcept;
        /// Make the blend images hold at least `extent`, retiring smaller
        /// ones until their last submission completes. Throws on failure.
        void reserveBlend(const vk::Vulkan& vk, VkExtent2D extent);
        void recordBlend(const vk::Vulkan& vk, VkCommandBuffer command, uint32_t imageIndex,
            size_t stagingIndex, const overlay_detail::Placement& placement);
        void disableBlend(const char* reason) noexcept;
        void forgetUnsubmittedBlend() noexcept;
        /// Free blend images whose last submission completed.
        void releaseIdleBlend(const vk::Vulkan& vk);

        struct Slot {
            std::optional<vk::CommandBuffer> commandBuffer;
            std::optional<vk::Semaphore> semaphore;
            std::optional<vk::Fence> fence;
            uint64_t serial{0};
            bool submitted{false};
        };
        struct Staging {
            std::optional<vk::Buffer> buffer;
            VkExtent2D extent{};
            ls::OverlayStyle style{ls::GameConfDefaults::overlayStyle};
            uint32_t opacityPercent{100};
            uint64_t version{0};
            size_t lastSlot{0};
            uint64_t lastSerial{0};
        };
        // Translucent-panel images. Every slot shares them: one queue's
        // submission order and a leading barrier serialize their use. Each
        // set owns its one-set pool, so retiring sets never exhausts a pool.
        struct BlendImages {
            std::optional<vk::DescriptorPool> pool;
            std::optional<vk::Image> backdrop;
            std::optional<vk::Image> panel;
            std::optional<vk::DescriptorSet> set;
            VkExtent2D capacity{};
            bool initialized{false};
            uint64_t uploadedVersion{0};
            size_t uploadedStaging{0};
            size_t lastSlot{0};
            uint64_t lastSerial{0};
        };
        // Translucent-panel images, created on the first translucent frame.
        // Outgrown sets retire until the last submission that used them
        // completes.
        struct Blend {
            std::optional<BlendImages> images;
            std::vector<BlendImages> retired;
        };

        // Immutable after construction.
        std::vector<VkImage> images;
        VkExtent2D extent{};
        overlay_detail::TexelFormat texelFormat;
        // Storage format that holds the presented image's bits for blending.
        VkFormat blendFormat{VK_FORMAT_UNDEFINED};
        // Why this swapchain cannot blend at all, or null when it can.
        const char* blendUnavailableReason{nullptr};
        present_diagnostics::RuntimeHealthPaths telemetryPaths;
        bool shadersRequested{false};
        bool shaderLayerLoaded{false};
        std::string shaderConfigPath;
        std::filesystem::path profileMetadataPath;
        VkDevice device{VK_NULL_HANDLE};
        PFN_vkWaitForFences waitForFences{nullptr};
        // The device's Vulkan object outlives every swapchain context.
        const vk::Vulkan* vulkan{nullptr};

        // Built once by the worker, published by blendPipelineReady, then
        // read-only until destruction. Declared before `blend` so descriptor
        // sets are destroyed first.
        std::optional<vk::Shader> blendShader;
        std::atomic<bool> blendPipelineReady{false};

        // Present thread only.
        std::vector<Slot> slots;
        std::vector<VkPipelineStageFlags> waitStages;
        VkQueue queue{VK_NULL_HANDLE};
        std::array<Staging, 2> staging;
        std::optional<size_t> currentStaging;
        Blend blend;
        uint64_t serial{0};
        bool running{false};
        bool failureLogged{false};

        ls::OverlayPosition rectanglePosition{ls::GameConfDefaults::overlayPosition};
        ls::OverlayBarPosition barPosition{ls::GameConfDefaults::overlayBarPosition};

        // Shared with the worker.
        std::atomic<ls::OverlayStyle> style{ls::GameConfDefaults::overlayStyle};
        std::atomic<uint8_t> size{static_cast<uint8_t>(ls::GameConfDefaults::overlaySize)};
        std::atomic<uint8_t> opacity{
            static_cast<uint8_t>(ls::GameConfDefaults::overlayOpacity)};
        // False when the swapchain, queue or formats cannot blend, or after a
        // blend failure; the worker then draws an opaque panel.
        std::atomic<bool> blendAvailable{false};
        OverlayFrameHistory realFrames;
        OverlayFrameHistory outputFrames;
        OverlayFrameHistory skippedFrames;
        std::mutex statusMutex;
        std::optional<PerformanceOverlayStatus> status;
        std::mutex panelMutex;
        std::vector<std::byte> panelTexels;
        VkExtent2D panelExtent{};
        ls::OverlayStyle panelStyle{ls::GameConfDefaults::overlayStyle};
        uint32_t panelOpacityPercent{100};
        uint64_t panelVersion{0};

        // Worker only.
        std::vector<uint64_t> realScratch;
        std::vector<uint64_t> outputScratch;
        std::vector<uint64_t> skippedScratch;
        std::vector<std::byte> workerTexels;
        overlay_detail::Metrics telemetry;
        std::optional<present_diagnostics::CpuTicks> previousCpu;
        std::optional<present_diagnostics::NvmlTelemetry> nvidia;
        bool nvidiaFailureLogged{false};
        std::chrono::steady_clock::time_point nextTelemetry{};
        std::chrono::steady_clock::time_point nextShaders{};
        ls::ProfileDisplayNames profileNames;
        std::optional<std::filesystem::file_time_type> profileNamesTime;
        std::array<std::pair<uint32_t, uint64_t>, 256> encodeCache{};
        bool renderFailureLogged{false};
        bool opaqueNoticeLogged{false};

        std::mutex wakeMutex;
        std::condition_variable_any wake;
        std::jthread worker;
    };

}
