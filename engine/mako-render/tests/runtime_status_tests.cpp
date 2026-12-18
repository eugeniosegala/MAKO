/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "runtime_status.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <locale>
#include <string>

#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/wait.h>

namespace {

    void expect(const bool condition, const char* message) {
        if (condition)
            return;
        std::cerr << "runtime status test failed: " << message << '\n';
        std::exit(1);
    }

    class LocalizedNumericPunctuation final : public std::numpunct<char> {
    protected:
        char do_decimal_point() const override {
            return ',';
        }

        char do_thousands_sep() const override {
            return '.';
        }

        std::string do_grouping() const override {
            return "\3";
        }
    };

}

int main() {
    {
        mako::layer::RuntimeStatusRecord failed;
        failed.requestedProfile.gpu = "unavailable GPU";
        failed.requestedProfile.frame_generation_enabled = true;
        failed.requestedProfile.scaling_enabled = true;
        failed.appliedProfile = failed.requestedProfile;
        failed.spatialScalingActive = true;
        failed.clearAppliedFrameGenerationBackend();
        const auto json = mako::layer::runtimeStatusJson(failed, 1, 2, 3, "frame-generation", 4);
        const auto appliedStart = json.find("\"applied\":");
        expect(appliedStart != std::string::npos, "missing applied profile");
        const auto applied = json.substr(appliedStart);
        const auto requested = json.substr(0, appliedStart);
        expect(requested.find("\"gpu\":\"unavailable GPU\"") != std::string::npos &&
                requested.find("\"frame_generation_enabled\":true") != std::string::npos,
            "failed GPU selection lost the requested settings");
        expect(applied.find("\"gpu\":null") != std::string::npos &&
                applied.find("\"frame_generation_enabled\":false") != std::string::npos &&
                applied.find("\"required_generated_capacity\":0") != std::string::npos &&
                applied.find("\"scaling_enabled\":true") != std::string::npos &&
                json.find("\"spatial_scaling\":{\"active\":true") != std::string::npos,
            "a rejected backend must clear only the applied FG settings");
    }
    mako::layer::RuntimeStatusRecord headroomStatus;
    headroomStatus.appliedProfile.gpu_headroom_percent = 15;
    headroomStatus.gpuHeadroomState = "frame-rate-floor";
    const auto headroomJson = mako::layer::runtimeStatusJson(headroomStatus, 1, 2, 3, "frame-generation", 4);
    expect(headroomJson.find("\"gpu_headroom_percent\":15") != std::string::npos &&
        headroomJson.find("\"gpu_headroom_state\":\"frame-rate-floor\"") != std::string::npos,
        "Headroom configuration and operational limitation must be distinct in runtime status");
    expect(headroomJson.find("\"display_refresh_hz\":null") != std::string::npos &&
        headroomJson.find("\"partitioned_output_limit_fps\":null") != std::string::npos,
        "An unknown display refresh and output limit must be reported as unknown");
    headroomStatus.displayRefreshHz = 90;
    headroomStatus.partitionedOutputLimitFps = 45;
    const auto limitedJson = mako::layer::runtimeStatusJson(headroomStatus, 1, 2, 3, "frame-generation", 4);
    expect(limitedJson.find("\"display_refresh_hz\":90") != std::string::npos &&
        limitedJson.find("\"partitioned_output_limit_fps\":45") != std::string::npos,
        "MAKO Decky must receive separate display and Partitioned output rates");
    ls::GameConf applied;
    applied.name = "game \"profile\"";
    applied.multiplier = 2;
    applied.adaptive = false;
    applied.hdr_quality = ls::HdrQuality::Quality;

    auto requested = applied;
    requested.multiplier = 5;
    requested.adaptive_fractional_real_frame_priority =
        ls::AdaptiveFractionalRealFramePriority::High;
    requested.performance_mode = true;
    requested.flow_scale = 0.5F;
    requested.adaptive_target_refresh_rate = true;
    requested.hdr_quality = ls::HdrQuality::Performance;
    requested.frame_generation_model = ls::FrameGenerationModel::LosslessScaling;
    requested.lsfg_model = ls::LsfgModel::Next;

    const mako::layer::RuntimeStatusRecord record{
        .phase = mako::layer::RuntimeApplicationPhase::Draining,
        .reason = "frame-generation-resources",
        .stateRevision = 9,
        .requestedProfile = requested,
        .appliedProfile = applied,
        .appliedGeneratedCapacity = 1,
        .frameGenerationActive = true,
        .frameGenerationPrivatePending = true,
        .spatialScalingActive = false,
        .spatialScalingActivationSupported = false,
        .spatialScalingInactiveReason =
            "gamescope-wsi-surface-unproven",
        .spatialScalingConstraintReason =
            "variable-surface-memory-budget",
        .spatialSourceWidth = 960,
        .spatialSourceHeight = 540,
        .spatialPresentationWidth = 1280,
        .spatialPresentationHeight = 720,
        .gamescopeTargetWidth = 1280,
        .gamescopeTargetHeight = 800,
        .spatialRequestedMethod = ls::ScalingMethod::Ls1,
        .spatialActiveMethod = ls::ScalingMethod::Mako,
        .spatialEffectiveFactor = 4.0 / 3.0,
        .spatialPipeline = "pre-frame-generation",
        .spatialSupersamplingActive = false,
        .spatialFallbackReason = "translator unavailable",
        .nonSupersamplingFactorCeiling = 4.0 / 3.0,
    };
    const auto json = mako::layer::runtimeStatusJson(
        record, 123, 321, 456, "frame-generation", 789
    );
    expect(json.find("\"schema_version\":5") != std::string::npos,
        "schema version missing");
    {
        // Editors map LSFG Next by reading both model fields per snapshot.
        const auto appliedAt = json.find("\"applied\":");
        expect(appliedAt != std::string::npos &&
                json.find("\"frame_generation_model\":\"lossless-scaling\",\"lsfg_model\":\"lsfg-next\"") < appliedAt &&
                json.find("\"lsfg_model\":\"lsfg-3.1\"", appliedAt) != std::string::npos,
            "requested and applied snapshots must name their LSFG model");
    }
    expect(json.find("\"frame_generation_unavailable\":null") != std::string::npos,
        "available Frame Generation must publish a null unavailable reason");
    expect(json.find("\"process_restart\":false,\"frame_generation_policy\":null}") != std::string::npos,
        "an applied multiplier must publish no waiting policy");
    auto waitingRecord = record;
    waitingRecord.swapchainRecreationPending = true;
    waitingRecord.pendingFrameGenerationMultiplier = 5;
    waitingRecord.pendingFrameGenerationAdaptive = true;
    expect(mako::layer::runtimeStatusJson(waitingRecord, 123, 321, 456, "frame-generation", 789)
                .find("\"frame_generation_policy\":{\"adaptive\":true,\"multiplier\":5,"
                    "\"partitioned_real_fps\":0}}") != std::string::npos,
        "a multiplier waiting for the game's swapchain must be named in the pending block");
    waitingRecord.pendingFrameGenerationAdaptive = false;
    waitingRecord.pendingFrameGenerationMultiplier = 4;
    waitingRecord.pendingFrameGenerationPartitionedRealFps = 35;
    expect(mako::layer::runtimeStatusJson(waitingRecord, 123, 321, 456, "frame-generation", 789)
                .find("\"frame_generation_policy\":{\"adaptive\":false,\"multiplier\":4,"
                    "\"partitioned_real_fps\":35}}") != std::string::npos,
        "a waiting Partitioned multiplier must carry its Real FPS");
    auto offscreenRecord = record;
    offscreenRecord.frameGenerationActive = false;
    offscreenRecord.frameGenerationUnavailableReason = "offscreen-x11-window";
    const auto offscreenJson = mako::layer::runtimeStatusJson(
        offscreenRecord, 123, 321, 456, "frame-generation", 789
    );
    expect(offscreenJson.find("\"frame_generation_unavailable\":{\"reason\":"
            "\"offscreen-x11-window\"}") != std::string::npos,
        "an offscreen window must publish its unavailable reason");
    expect(json.find("\"phase\":\"draining\"") != std::string::npos,
        "phase missing");
    expect(json.find("\"process_start_ticks\":321") != std::string::npos,
        "process start identity missing");
    expect(json.find("game \\\"profile\\\"") != std::string::npos,
        "profile name was not JSON escaped");
    expect(json.find("\"multiplier\":5") != std::string::npos,
        "requested multiplier missing");
    expect(json.find("\"adaptive_target_refresh_rate\":true") != std::string::npos &&
            json.find("\"adaptive_target_refresh_rate\":false") != std::string::npos,
        "requested and applied refresh targeting choices missing");
    expect(json.find("\"hdr_quality\":\"performance\"") != std::string::npos &&
            json.find("\"hdr_quality\":\"quality\"") != std::string::npos,
        "requested and applied HDR precision choices missing");
    expect(json.find(
            "\"adaptive_fractional_real_frame_priority\":\"high\""
        ) != std::string::npos,
        "requested Fractional real-frame priority missing");
    expect(json.find("\"frame_generation_provisioned\":true") !=
            std::string::npos,
        "Frame Generation provisioning state missing");
    expect(json.find("\"gamescope_vrr_mode\":\"follow-steam\"") !=
            std::string::npos,
        "Gamescope VRR preference missing from the requested profile");
    expect(json.find("\"required_generated_capacity\":4") !=
            std::string::npos,
        "requested capacity missing");
    expect(json.find("\"applied_generated_capacity\":1") !=
            std::string::npos,
        "applied capacity missing");
    expect(json.find("\"frame_generation_active\":true") !=
            std::string::npos,
        "effective frame generation state missing");
    expect(json.find("frame_generation_menu_suspended") ==
            std::string::npos,
        "runtime status retained the retired menu-suspension field");
    expect(json.find("\"presentation_width\":1280") !=
            std::string::npos,
        "spatial presentation width missing");
    expect(json.find("\"requested_method\":\"ls1\"") !=
            std::string::npos,
        "requested spatial method missing");
    expect(json.find("\"active_method\":\"mako\"") !=
            std::string::npos,
        "active spatial method missing");
    expect(json.find("\"pipeline\":\"pre-frame-generation\"") !=
            std::string::npos,
        "spatial pipeline placement missing");
    expect(json.find("\"fallback_reason\":\"translator unavailable\"") !=
            std::string::npos,
        "spatial fallback reason missing");
    expect(json.find(
            "\"constraint_reason\":\"variable-surface-memory-budget\""
        ) != std::string::npos,
        "spatial constraint reason missing");
    expect(json.find("\"non_supersampling_factor_ceiling\":1.33333") !=
            std::string::npos,
        "spatial scaling display ceiling missing");

    // MAKO Scaler's anti-aliasing follows the published Scaling state like
    // its other fields: suppressed while Scaling is inactive.
    expect(json.find("\"anti_aliasing_active\":false,"
            "\"anti_aliasing_inactive_reason\":null") != std::string::npos &&
            json.find("\"scaling_anti_aliasing\":false") != std::string::npos,
        "inactive Scaling must publish no anti-aliasing state");
    {
        auto antiAliased = record;
        antiAliased.spatialScalingActive = true;
        antiAliased.appliedProfile.scaling_enabled = true;
        antiAliased.appliedProfile.scaling_anti_aliasing = true;
        antiAliased.spatialAntiAliasingActive = true;
        const auto activeJson = mako::layer::runtimeStatusJson(
            antiAliased, 123, 321, 456, "frame-generation", 789);
        expect(activeJson.find("\"anti_aliasing_active\":true,"
                "\"anti_aliasing_inactive_reason\":null") != std::string::npos &&
                activeJson.find("\"scaling_anti_aliasing\":true") != std::string::npos,
            "active anti-aliasing missing from the spatial status");
        antiAliased.spatialAntiAliasingActive = false;
        antiAliased.spatialAntiAliasingInactiveReason = "hdr-output";
        const auto hdrJson = mako::layer::runtimeStatusJson(
            antiAliased, 123, 321, 456, "frame-generation", 789);
        expect(hdrJson.find("\"anti_aliasing_active\":false,"
                "\"anti_aliasing_inactive_reason\":\"hdr-output\"") !=
                std::string::npos,
            "unavailable anti-aliasing must publish its reason code");
    }

    // HDR can resize a smaller window to the display with user Scaling off.
    // Follow the applied setting across window replacements and restart-pending
    // toggle edits, while retaining the actual transport dimensions.
    for (const bool scalingApplied : {false, true}) {
        for (const bool scalingRequested : {false, true}) {
            for (const uint32_t sourceWidth : {2560U, 3840U, 2560U}) {
                auto windowRecord = record;
                windowRecord.appliedProfile.scaling_enabled = scalingApplied;
                windowRecord.requestedProfile.scaling_enabled = scalingRequested;
                windowRecord.spatialScalingActive = sourceWidth != 3840;
                windowRecord.spatialSourceWidth = sourceWidth;
                windowRecord.spatialPresentationWidth = 3840;
                const auto windowJson = mako::layer::runtimeStatusJson(
                    windowRecord, 123, 321, 456, "frame-generation", 789
                );
                const bool featureActive = scalingApplied && sourceWidth != 3840;
                expect(windowJson.find(featureActive
                        ? "\"spatial_scaling\":{\"active\":true"
                        : "\"spatial_scaling\":{\"active\":false") != std::string::npos,
                    "internal display resize or a pending toggle changed Scaling status");
                expect(windowJson.find("\"presentation_width\":3840") != std::string::npos &&
                        windowJson.find("\"frame_generation_active\":true") != std::string::npos,
                    "Scaling status filtering hid transport dimensions or Frame Generation");
            }
        }
    }

    const auto previousLocale = std::locale();
    std::locale::global(std::locale(
        std::locale::classic(), new LocalizedNumericPunctuation
    ));
    const auto localeIndependentJson = mako::layer::runtimeStatusJson(
        record, 1234567, 2345678, 3456789, "frame-generation", 4567890
    );
    std::locale::global(previousLocale);
    expect(localeIndependentJson.find("\"pid\":1234567") !=
            std::string::npos,
        "application locale changed the runtime PID");
    expect(localeIndependentJson.find("\"context\":3456789") !=
            std::string::npos,
        "application locale changed the runtime context ID");
    expect(localeIndependentJson.find("\"presentation_width\":1280") !=
            std::string::npos,
        "application locale changed a runtime extent");
    expect(localeIndependentJson.find("\"effective_factor\":1.33333") !=
            std::string::npos,
        "application locale changed a runtime floating-point value");

    const auto temporaryRoot = std::filesystem::temp_directory_path() /
        ("mako-runtime-status-test-" +
         std::to_string(static_cast<uint64_t>(::getpid())));
    std::filesystem::create_directories(temporaryRoot);
    const auto configPath = temporaryRoot / "conf.toml";
    expect(::setenv("MAKO_CONFIG", configPath.c_str(), 1) == 0,
        "failed to set MAKO_CONFIG");

    const auto runtimeRoot = temporaryRoot / "runtime-state";
    std::filesystem::create_directories(runtimeRoot);
    {
        using mako::layer::readSteamFrameLimit;
        const auto path = runtimeRoot / "steam-frame-limit";
        expect(!readSteamFrameLimit(3240220), "standalone Renderer must work without Decky");
        const int writer = ::open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        expect(writer >= 0 && ::flock(writer, LOCK_EX | LOCK_NB) == 0,
            "could not lock test Steam frame limit");
        std::ofstream(path) << "3240220 60\n";
        expect(readSteamFrameLimit(3240220) == 60 && !readSteamFrameLimit(730),
            "only the running Steam game may use its limit");
        std::ofstream(path) << "4294967295 1000\n";
        expect(readSteamFrameLimit(UINT32_MAX) == 1000, "full-width shortcut ID or FPS was truncated");
        std::ofstream(path) << "3240220 0\n";
        expect(readSteamFrameLimit(3240220) == 0, "explicitly disabled must differ from missing");
        for (const auto* bad : {"", "3240220\n", "3240220 -1\n", "3240220 1001\n",
                "3240220 60", "3240220 60x\n", "3240220 60\nmore\n", "3240220 000000060\n"}) {
            std::ofstream(path) << bad;
            expect(!readSteamFrameLimit(3240220), "invalid Steam frame limit accepted");
        }
        std::ofstream(path) << "3240220 90\n";
        ::close(writer);
        expect(!readSteamFrameLimit(3240220), "stale Steam reading survived publisher exit");
        std::filesystem::remove(path);
    }
    const auto staleStatusPath = runtimeRoot /
        "101-202-frame-generation-303.json";
    const auto staleLivenessPath = runtimeRoot /
        "101-202-frame-generation-303.json.lock";
    const auto orphanStatusPath = runtimeRoot /
        "102-spatial-scaling-304.json";
    const auto orphanTemporaryPath = runtimeRoot /
        "103-204-frame-generation-305.json.tmp";
    const auto orphanLivenessPath = runtimeRoot /
        "104-205-spatial-scaling-306.json.lock";
    const auto heldStatusPath = runtimeRoot /
        "105-206-frame-generation-307.json";
    const auto heldLivenessPath = runtimeRoot /
        "105-206-frame-generation-307.json.lock";
    const auto linkedStatusPath = runtimeRoot /
        "106-207-frame-generation-308.json";
    const auto linkedStatusTarget = temporaryRoot / "linked-target";
    const auto protectedStatusPath = runtimeRoot /
        "107-208-frame-generation-309.json";
    const auto protectedLivenessPath = runtimeRoot /
        "107-208-frame-generation-309.json.lock";
    const auto unrelatedJsonPath = runtimeRoot / "user-notes.json";
    std::ofstream(staleStatusPath) << "stale";
    std::ofstream(staleLivenessPath) << "stale";
    std::ofstream(orphanStatusPath) << "orphan";
    std::ofstream(orphanTemporaryPath) << "temporary";
    std::ofstream(orphanLivenessPath) << "orphan";
    std::ofstream(heldStatusPath) << "held";
    std::ofstream(linkedStatusTarget) << "target";
    std::ofstream(protectedStatusPath) << "protected";
    std::ofstream(unrelatedJsonPath) << "unrelated";
    std::filesystem::create_directory(protectedLivenessPath);
    std::filesystem::create_symlink(linkedStatusTarget, linkedStatusPath);
    const auto heldDescriptor = ::open(
        heldLivenessPath.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600
    );
    expect(heldDescriptor >= 0,
        "failed to create held cleanup-test liveness lock");
    expect(::flock(heldDescriptor, LOCK_EX | LOCK_NB) == 0,
        "failed to hold cleanup-test liveness lock");

    std::filesystem::path statusPath;
    std::filesystem::path livenessPath;
    {
        mako::layer::RuntimeStatusPublisher publisher(
            456, "frame-generation"
        );
        expect(!std::filesystem::exists(staleStatusPath) &&
                !std::filesystem::exists(staleLivenessPath),
            "unlocked stale status pair was not pruned at startup");
        expect(!std::filesystem::exists(orphanStatusPath),
            "orphan status was not pruned at startup");
        expect(!std::filesystem::exists(orphanTemporaryPath),
            "orphan temporary status was not pruned at startup");
        expect(!std::filesystem::exists(orphanLivenessPath),
            "orphan liveness lock was not pruned at startup");
        expect(std::filesystem::exists(heldStatusPath) &&
                std::filesystem::exists(heldLivenessPath),
            "held status pair was pruned while its publisher was active");
        expect(std::filesystem::is_symlink(linkedStatusPath) &&
                std::filesystem::exists(linkedStatusTarget),
            "orphan status symlink was followed or removed");
        expect(std::filesystem::exists(protectedStatusPath) &&
                std::filesystem::exists(protectedLivenessPath),
            "unopenable status pair blocked startup or was removed");
        expect(std::filesystem::exists(unrelatedJsonPath),
            "an unrelated JSON file was removed from runtime-state");
        statusPath = publisher.path();
        livenessPath = statusPath;
        livenessPath += ".lock";
        publisher.publish(record);
        expect(std::filesystem::is_regular_file(statusPath),
            "atomic status file was not published");
        std::ifstream input(statusPath, std::ios::binary);
        const std::string published{
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>()
        };
        expect(published.find("\"state_revision\":9") !=
                std::string::npos,
            "published state revision missing");
        const auto competingDescriptor = ::open(
            livenessPath.c_str(), O_RDWR | O_CLOEXEC
        );
        expect(competingDescriptor >= 0,
            "runtime liveness lock was not published");
        expect(::flock(competingDescriptor, LOCK_EX | LOCK_NB) != 0,
            "runtime liveness lock was not held by its publisher");
        ::close(competingDescriptor);
    }
    expect(!std::filesystem::exists(statusPath),
        "status file was not retired with its context");
    expect(!std::filesystem::exists(livenessPath),
        "liveness lock was not retired with its context");
    expect(::flock(heldDescriptor, LOCK_UN) == 0,
        "failed to release cleanup-test liveness lock");
    ::close(heldDescriptor);
    {
        mako::layer::RuntimeStatusPublisher publisher(
            789, "frame-generation"
        );
        expect(std::filesystem::exists(heldStatusPath) &&
                std::filesystem::exists(heldLivenessPath),
            "runtime-state cleanup repeated within one Renderer process");
    }
    const auto cleanupChild = ::fork();
    expect(cleanupChild >= 0,
        "failed to create next-process cleanup test child");
    if (cleanupChild == 0) {
        bool stalePairRemoved = false;
        {
            mako::layer::RuntimeStatusPublisher publisher(
                987, "frame-generation"
            );
            stalePairRemoved =
                !std::filesystem::exists(heldStatusPath) &&
                !std::filesystem::exists(heldLivenessPath);
        }
        ::_exit(stalePairRemoved ? 0 : 1);
    }
    int cleanupChildStatus = 0;
    expect(::waitpid(cleanupChild, &cleanupChildStatus, 0) == cleanupChild,
        "failed to wait for next-process cleanup test child");
    expect(WIFEXITED(cleanupChildStatus) &&
            WEXITSTATUS(cleanupChildStatus) == 0,
        "a new Renderer process did not prune the stale status pair");
    std::filesystem::remove_all(temporaryRoot);
    return 0;
}
