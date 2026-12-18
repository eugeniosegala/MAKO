/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "mako-common/configuration/config.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace mako::layer {

    /// Live MAKO Decky setting for the current Steam game. Background reader only.
    [[nodiscard]] std::optional<uint32_t> readSteamFrameLimit(uint32_t appId);

    enum class RuntimeApplicationPhase : uint8_t {
        Active,
        Debouncing,
        Preparing,
        Draining,
        Failed,
        SwapchainRecreation,
        ProcessRestart,
    };

    [[nodiscard]] constexpr std::string_view runtimeApplicationPhaseName(
            const RuntimeApplicationPhase phase) noexcept {
        switch (phase) {
            case RuntimeApplicationPhase::Active:
                return "active";
            case RuntimeApplicationPhase::Debouncing:
                return "debouncing";
            case RuntimeApplicationPhase::Preparing:
                return "preparing";
            case RuntimeApplicationPhase::Draining:
                return "draining";
            case RuntimeApplicationPhase::Failed:
                return "failed";
            case RuntimeApplicationPhase::SwapchainRecreation:
                return "swapchain-recreation";
            case RuntimeApplicationPhase::ProcessRestart:
                return "process-restart";
        }
        return "failed";
    }

    struct RuntimeStatusRecord {
        RuntimeApplicationPhase phase{RuntimeApplicationPhase::Active};
        std::string reason{"configuration"};
        uint64_t stateRevision{0};
        ls::GameConf requestedProfile;
        ls::GameConf appliedProfile;
        size_t appliedGeneratedCapacity{0};
        bool frameGenerationActive{false};
        // Why Frame Generation cannot run for this swapchain at all, and the
        // state of Wine's compatibility switch for that cause.
        std::optional<std::string_view> frameGenerationUnavailableReason;
        std::string_view gpuHeadroomState{"off"};
        // The display refresh Partitioned fills: Gamescope's, or RandR's on the
        // desktop. MAKO Decky sizes Partitioned's split by it.
        std::optional<uint32_t> displayRefreshHz;
        std::optional<uint32_t> partitionedOutputLimitFps;
        bool frameGenerationPrivatePending{false};
        bool spatialPrivatePending{false};
        bool swapchainRecreationPending{false};
        bool processRestartPending{false};
        // The Fixed or Partitioned multiplier, or Adaptive ceiling, that
        // waits for a game swapchain with room for it, so Live Status can
        // name it; Partitioned also carries its requested Real FPS.
        std::optional<size_t> pendingFrameGenerationMultiplier;
        bool pendingFrameGenerationAdaptive{false};
        uint32_t pendingFrameGenerationPartitionedRealFps{0};
        // Private spatial work; publication also requires applied Scaling.
        bool spatialScalingActive{false};
        bool spatialScalingActivationSupported{true};
        std::optional<std::string> spatialScalingInactiveReason;
        std::optional<std::string> spatialScalingConstraintReason;
        uint32_t spatialSourceWidth{0};
        uint32_t spatialSourceHeight{0};
        uint32_t spatialPresentationWidth{0};
        uint32_t spatialPresentationHeight{0};
        uint32_t gamescopeTargetWidth{0};
        uint32_t gamescopeTargetHeight{0};
        ls::ScalingMethod spatialRequestedMethod{ls::ScalingMethod::Native};
        ls::ScalingMethod spatialActiveMethod{ls::ScalingMethod::Native};
        double spatialEffectiveFactor{1.0};
        std::string spatialPipeline{"inactive"};
        bool spatialSupersamplingActive{false};
        std::optional<std::string> spatialFallbackReason;
        // MAKO Scaler's optional SMAA stage and the stable code for why a
        // request is not running (see SpatialScaler).
        bool spatialAntiAliasingActive{false};
        std::optional<std::string> spatialAntiAliasingInactiveReason;
        std::optional<double> nonSupersamplingFactorCeiling;
        std::optional<std::string> error;

        // The game can keep its native swapchain or an independent scaler
        // after backend startup fails. Neither path has an applied FG GPU.
        void clearAppliedFrameGenerationBackend() noexcept {
            appliedProfile.gpu.reset();
            appliedProfile.frame_generation_enabled = false;
        }
    };

    /// Publish the current requested-versus-applied runtime state for Decky
    /// and other local controllers. Writes occur only when state changes, use
    /// atomic replacement, and never participate in the presentation result.
    class RuntimeStatusPublisher {
    public:
        RuntimeStatusPublisher() = default;
        RuntimeStatusPublisher(uint64_t contextId, std::string_view role);
        RuntimeStatusPublisher(const RuntimeStatusPublisher&) = delete;
        RuntimeStatusPublisher& operator=(const RuntimeStatusPublisher&) = delete;
        RuntimeStatusPublisher(RuntimeStatusPublisher&& other) noexcept;
        RuntimeStatusPublisher& operator=(RuntimeStatusPublisher&& other) noexcept;
        ~RuntimeStatusPublisher();

        void publish(const RuntimeStatusRecord& status) noexcept;

        [[nodiscard]] const std::filesystem::path& path() const noexcept {
            return this->statusPath;
        }

    private:
        void remove() noexcept;

        std::filesystem::path statusPath;
        std::filesystem::path livenessPath;
        int livenessDescriptor{-1};
        uint64_t contextId{0};
        std::string role;
    };

    [[nodiscard]] std::string runtimeStatusJson(
        const RuntimeStatusRecord& status, uint64_t processId,
        uint64_t processStartTicks, uint64_t contextId, std::string_view role,
        int64_t updatedUnixMilliseconds);

}
