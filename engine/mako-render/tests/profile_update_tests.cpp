/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "profile_update.hpp"
#include "frame_generation_backend.hpp"
#include "swapchain/create_policy.hpp"
#include "x11_presentation_target.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>
#include <string_view>

using namespace mako::layer;

namespace {
    void expect(const bool condition, const std::string_view message) {
        if (condition)
            return;
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }

    ls::GameConf adaptiveProfile() {
        return {
            .name = "Adaptive",
            .active_in = {"game"},
            .multiplier = 2,
            .frame_generation_enabled = true,
            .frame_generation_model = ls::FrameGenerationModel::LosslessScaling,
            .base_fps_cap = 0,
            .adaptive = true,
            .adaptive_auto_base_fps_cap = false,
            .adaptive_fractional_real_frame_priority =
                ls::AdaptiveFractionalRealFramePriority::Auto,
            .target_fps = 90,
            .adaptive_max_multiplier = 3,
            .adaptive_stable_cadence = false,
            .dynamic_cadence_recovery = false,
            .dynamic_cadence_probe_interval_seconds = 2.0F,
            .flow_scale = 1.0F,
            .performance_mode = false,
            .pacing = ls::Pacing::None,
        };
    }
}

int main() {
    {
        // Partitioned's Real FPS and the Real FPS Limit both cap real frames: the lower one applies, outside Adaptive.
        ls::GameConf partitioned;
        partitioned.frame_generation_provisioned = true;
        partitioned.frame_generation_enabled = true;
        partitioned.multiplier = 3;
        partitioned.partitioned_real_fps = 60;
        expect(realFrameLimit(partitioned) == 60 && effectiveBaseFpsCap(partitioned, 120) == 60.0,
            "Partitioned's Real FPS must cap real frames on its own");
        partitioned.base_fps_cap = 45;
        expect(realFrameLimit(partitioned) == 45 && effectiveBaseFpsCap(partitioned, 120) == 45.0,
            "A lower Real FPS Limit must apply instead of Partitioned's Real FPS");
        partitioned.base_fps_cap = 90;
        expect(realFrameLimit(partitioned) == 60,
            "A higher Real FPS Limit must leave Partitioned's Real FPS in place");
        partitioned.adaptive_stable_cadence = true;
        expect(!fixedSmoothCadenceFifoEligible(partitioned, true, false, 120),
            "Partitioned must keep its refresh budget instead of Smooth Cadence's full multiplier");
        auto adaptive = partitioned;
        adaptive.adaptive = true;
        adaptive.adaptive_auto_base_fps_cap = false;
        adaptive.base_fps_cap = 0;
        expect(realFrameLimit(adaptive) == 0,
            "Partitioned's Real FPS must not apply to Adaptive");
        auto fixed = partitioned;
        fixed.partitioned_real_fps = 0;
        fixed.base_fps_cap = 0;
        expect(realFrameLimit(fixed) == 0 && fixedSmoothCadenceFifoEligible(fixed, true, false, 120),
            "Fixed without a limit must keep Smooth Cadence's full multiplier");
        expect(partitionedOutputLimit(partitioned, 90, 45) == 45 &&
                realFrameLimit(partitioned) == 60,
            "A lower compositor limit must constrain total output without changing Real FPS");
        expect(!partitionedOutputLimit(partitioned, 90, std::nullopt) &&
                !partitionedOutputLimit(partitioned, std::nullopt, 45) &&
                !partitionedOutputLimit(partitioned, 90, 0) &&
                !partitionedOutputLimit(partitioned, 90, 90) &&
                !partitionedOutputLimit(partitioned, 90, 120) &&
                !partitionedOutputLimit(fixed, 90, 45) &&
                !partitionedOutputLimit(adaptive, 90, 45),
            "Only Partitioned with a verified lower rate should replace its output budget");
        partitioned.frame_generation_refresh_threshold = 60;
        expect(partitionedOutputLimit(partitioned, 90, 45) == 45 &&
                !partitionedOutputLimit(partitioned, 60, 45),
            "The refresh guard must use the panel rate even with a lower output limit");
        partitioned.frame_generation_enabled = false;
        expect(!partitionedOutputLimit(partitioned, 90, 45),
            "Disabled generation must clear the Partitioned output limit");
        // Outside Gamescope the refresh guard pauses on RandR's rate, and only
        // that paused state reaches the Gamescope-fed rules.
        auto guarded = fixed;
        guarded.frame_generation_refresh_threshold = 60;
        expect(desktopRefreshGuard(guarded, 60) == std::optional<uint32_t>{60} &&
                !effectiveFrameGenerationEnabled(guarded, desktopRefreshGuard(guarded, 60)) &&
                !desktopRefreshGuard(guarded, 120) &&
                effectiveFrameGenerationEnabled(guarded, desktopRefreshGuard(guarded, 120)) &&
                !desktopRefreshGuard(fixed, 60) && !desktopRefreshGuard(guarded, std::nullopt),
            "The desktop refresh guard must pause at or below its threshold and pass nothing on otherwise");
        auto matched = fixed;
        matched.adaptive = true;
        matched.adaptive_target_refresh_rate = true;
        matched.target_fps = 90;
        expect(adaptiveTargetFpsForDisplay(matched.target_fps, true, true, 120) == 120 &&
                adaptiveTargetFpsForDisplay(matched.target_fps, true, true, std::nullopt) == 90,
            "Match Display Refresh Rate must follow a desktop refresh and fall back without one");
        // A desktop display's refresh comes from its RandR mode: 3840x2160 at 120 Hz (CTA timing),
        // 1920x1080 at 59.94 Hz, and a doubled scan.
        expect(std::abs(mako::layer::x11ModeRefreshHz(1188000000, 4400, 2250, 0) - 120.0) < 0.01 &&
                std::abs(mako::layer::x11ModeRefreshHz(148350000, 2200, 1125, 0) - 59.94) < 0.01 &&
                std::abs(mako::layer::x11ModeRefreshHz(25175000, 800, 525, 32) - 29.97) < 0.01 &&
                mako::layer::x11ModeRefreshHz(0, 800, 525, 0) == 0.0,
            "RandR mode timing must give the display's refresh rate");
    }
    {
        using namespace std::chrono_literals;
        X11LimiterCadence cadence;
        auto shown = X11LimiterCadence::TimePoint{} + 10s;
        const auto sample = [&](const auto step, const unsigned count = 12) {
            for (unsigned i = 0; i < count; ++i)
                cadence.observe(shown += step);
            return cadence.fps(shown);
        };
        expect(!sample(22222us), "X11 must not infer a limiter without Gamescope feedback");
        cadence.monitor(90);
        cadence.observe(shown);
        expect(!sample(22222us, 11) && sample(44444us, 1) == 45,
            "A missed vblank must not reduce a confirmed 45 FPS limit on 90 Hz");
        expect(sample(33333us) == 30 && !cadence.fps(shown + 3s),
            "A live move to 30 FPS must expire without fresh evidence");
        expect(!sample(11111us), "Returning to 90 FPS must clear the lower cap");
        expect(!sample(16667us), "Fractional vblank steps must not establish a limit");
        expect(sample(22222us) == 45 && !sample(300ms, 1),
            "A long gap must discard pre-suspension cadence");
        expect(sample(22222us) == 45, "A resumed clock must measure the limit afresh");
        cadence.monitor(120);
        expect(!cadence.fps(shown), "A display change must invalidate the previous estimate");
        cadence.observe(shown);
        expect(sample(16667us) == 60, "Two vblanks at 120 Hz must give 60 FPS");
        cadence.monitor(0);
        expect(!cadence.fps(shown), "Disabling feedback must immediately clear the estimate");
        const auto cleared = mergeGamescopePresentationFeedback(
            {.limiterEnabled = true, .steamFrameLimitFps = 60}, {});
        expect(!cleared.limiterEnabled && !cleared.steamFrameLimitFps,
            "Missing feedback must release both the estimator and the game's Steam limit");
    }
    {
        // GTA V Enhanced at 40 real on a 120 Hz VRR display with Steam at 60.
        // The saved 3x ceiling must survive the temporary split and its removal.
        ls::GameConf split;
        split.frame_generation_provisioned = split.frame_generation_enabled = true;
        split.partitioned_real_fps = 40;
        split.multiplier = 3;
        split.adaptive_stable_cadence = true;
        auto feedback = GamescopePresentationFeedback{.vrrActive = true};
        for (const auto fps : {60U, 90U, 0U, 120U, 60U}) {
            feedback = mergeGamescopePresentationFeedback(feedback,
                {.vrrActive = true, .steamFrameLimitFps = fps});
            const auto limit = partitionedOutputLimit(split, 120, feedback.steamFrameLimitFps);
            FixedRefreshBudget budget;
            size_t generated = 0;
            for (int i = 0; i <= 40; ++i)
                generated += budget.plan(FixedRefreshBudget::TimePoint{} +
                    std::chrono::milliseconds(i * 25), limit.value_or(120), split.multiplier - 1,
                    fixedSmoothCadenceFifoEligible(split, true, false, 120), {}, realFrameLimit(split), true);
            expect(generated == (fps ? fps : 120) - 40 && split.multiplier == 3,
                "Steam's active limit must budget the split independently of VRR and saved ceiling");
        }
    }
    {
        // GTA V reached Fixed 4x live, then asked for 5x on a game swapchain with room for 3 generated frames.
        ls::GameConf fixed;
        fixed.frame_generation_provisioned = true;
        fixed.frame_generation_enabled = true;
        fixed.multiplier = 4;
        fixed.adaptive_max_multiplier = 3;
        auto five = fixed;
        five.multiplier = 5;
        auto plan = planProfileUpdate(fixed, five, 3, true);
        expect(plan.decision.swapchainRecreationDeferred && plan.appliedProfile.multiplier == 4 &&
                pendingFrameGenerationPolicy(five, plan.appliedProfile, true) ==
                    PendingFrameGenerationPolicy{false, 5},
            "A Fixed multiplier beyond the game swapchain must be named as waiting");
        auto adaptive = fixed;
        adaptive.adaptive = true;
        adaptive.adaptive_max_multiplier = 5;
        plan = planProfileUpdate(fixed, adaptive, 3, true);
        expect(plan.decision.swapchainRecreationDeferred && !plan.appliedProfile.adaptive &&
                pendingFrameGenerationPolicy(adaptive, plan.appliedProfile, true) ==
                    PendingFrameGenerationPolicy{true, 5} &&
                !pendingFrameGenerationPolicy(adaptive, adaptive, true),
            "A waiting switch to Adaptive must name its ceiling and clear once applied");
        plan = planProfileUpdate(fixed, five, 3, true, false, true);
        expect(plan.decision.frameGenerationPrivateRebuild && !plan.decision.swapchainRecreationDeferred &&
                !pendingFrameGenerationPolicy(five, plan.appliedProfile, plan.decision.swapchainRecreationDeferred),
            "A private rebuild in progress is still applying, not waiting for the game");
        auto three = fixed;
        three.multiplier = 3;
        plan = planProfileUpdate(fixed, three, 3, true);
        expect(plan.appliedProfile.multiplier == 3 &&
                !pendingFrameGenerationPolicy(three, plan.appliedProfile, true),
            "A lower multiplier applies live and never waits");
        auto partitioned = fixed;
        partitioned.partitioned_real_fps = 35;
        partitioned.multiplier = 5;
        expect(pendingFrameGenerationPolicy(partitioned, fixed, true) ==
                    PendingFrameGenerationPolicy{false, 5, 35},
            "A waiting Partitioned multiplier must carry its Real FPS");
        five.frame_generation_provisioned = false;
        expect(!pendingFrameGenerationPolicy(five, fixed, true),
            "Without Frame Generation no multiplier waits");

        // In Game Mode most games recreate their swapchain only at a restart, so the frame-generation role asks
        // for one maintenance1-fenced recreation instead of waiting for one.
        five.frame_generation_provisioned = true;
        const auto growth = planProfileUpdate(fixed, five, 3, true).decision;
        expect(growth.generatedFrameCapacityExceeded && !growth.frameGenerationPrivateRebuild &&
                guardedLiveProfileResourceRecreationAvailable(growth, true, true, true, true, true),
            "Capacity growth beyond the game's swapchain must request one recreation from the Gamescope FG role");
        expect(!guardedLiveProfileResourceRecreationAvailable(growth, true, true, true, false, false),
            "A capability-only Gamescope role must not request recreation for capacity growth");
        expect(!guardedLiveProfileResourceRecreationAvailable(growth, true, false, true, true, true),
            "Capacity growth must keep waiting without retirement proof");
        expect(!guardedLiveProfileResourceRecreationAvailable(growth, true, true, true, false, true),
            "The legacy split's upper FG role keeps waiting for a natural recreation");
        auto growthWithFactor = five;
        growthWithFactor.scaling_enabled = true;
        growthWithFactor.scaling_method = ls::ScalingMethod::Mako;
        auto scaledFixed = fixed;
        scaledFixed.scaling_enabled = true;
        scaledFixed.scaling_method = ls::ScalingMethod::Mako;
        growthWithFactor.scaling_factor = scaledFixed.scaling_factor + 0.25F;
        const auto combined = planProfileUpdate(scaledFixed, growthWithFactor, 3, true, true).decision;
        expect(combined.spatialScalingChanged && combined.generatedFrameCapacityExceeded &&
                !guardedLiveProfileResourceRecreationAvailable(combined, true, true, true, false, true) &&
                guardedLiveProfileResourceRecreationAvailable(combined, true, true, true, true, true),
            "With a pending extent change, only the layer that owns the scaler sends the single recreation request");
    }
    {
        ls::GameConf current;
        current.overlay_position = ls::OverlayPosition::BottomRight;
        auto requested = current;
        requested.overlay_style = ls::OverlayStyle::Bar;
        requested.overlay_bar_position = ls::OverlayBarPosition::Bottom;
        const auto plan = planProfileUpdate(current, requested, 2, true);
        expect(!plan.decision.processRestartDeferred && !plan.decision.swapchainRecreationDeferred &&
                !plan.decision.frameGenerationPrivateRebuild &&
                plan.appliedProfile.overlay_style == ls::OverlayStyle::Bar &&
                plan.appliedProfile.overlay_bar_position == ls::OverlayBarPosition::Bottom &&
                plan.appliedProfile.overlay_position == ls::OverlayPosition::BottomRight,
            "Changing the overlay layout applies live and retains the dormant rectangle position");
    }
    for (const auto requested : {ls::FrameGenerationModel::MakoFg, ls::FrameGenerationModel::LosslessScaling}) {
        std::vector<ls::FrameGenerationModel> attempts;
        size_t notices = 0;
        const auto initialize = [&](ls::FrameGenerationModel model) {
            attempts.push_back(model);
            if (model == ls::FrameGenerationModel::LosslessScaling)
                throw std::runtime_error("missing or unsupported Lossless.dll");
        };
        const auto applied = initializeFrameGenerationBackend(requested, initialize,
            [&](const std::exception&) { ++notices; });
        expect(applied == ls::FrameGenerationModel::MakoFg &&
                attempts.size() == (requested == ls::FrameGenerationModel::MakoFg ? 1U : 2U) &&
                notices == (requested == ls::FrameGenerationModel::MakoFg ? 0U : 1U),
            "Missing or incompatible optional LSFG falls back once to MAKO FG");
    }
    {
        size_t attempts = 0;
        const auto applied = initializeFrameGenerationBackend(ls::FrameGenerationModel::LosslessScaling,
            [&](auto) { ++attempts; }, [](const auto&) { expect(false, "Supported LSFG must not fall back"); });
        expect(applied == ls::FrameGenerationModel::LosslessScaling && attempts == 1,
            "Supported Lossless Scaling remains selectable");
        for (const auto requested : {ls::FrameGenerationModel::MakoFg, ls::FrameGenerationModel::LosslessScaling}) {
            attempts = 0;
            bool rejected = false;
            try {
                initializeFrameGenerationBackend(requested,
                    [&](auto) { ++attempts; throw std::runtime_error("backend unavailable"); }, [](const auto&) {});
            } catch (const std::runtime_error& error) {
                rejected = std::string_view(frameGenerationInitializationDetail(error)) == "backend unavailable";
            }
            expect(rejected && attempts == (requested == ls::FrameGenerationModel::MakoFg ? 1U : 2U),
                "A failed MAKO FG fallback propagates without loops or retries");
        }
        const std::runtime_error emptyDetail("");
        expect(std::string_view(frameGenerationInitializationDetail(emptyDetail)) == "no error detail from the backend",
            "a backend failure with an empty description needs a readable startup diagnostic");
    }
    {
        for (const auto model : {ls::FrameGenerationModel::LosslessScaling, ls::FrameGenerationModel::MakoFg}) {
            ls::GameConf current;
            current.frame_generation_model = model;
            auto requested = current;
            requested.frame_generation_model = model == ls::FrameGenerationModel::MakoFg
                ? ls::FrameGenerationModel::LosslessScaling : ls::FrameGenerationModel::MakoFg;
            requested.base_fps_cap = 30;
            const auto projection = projectProcessStaticProfileForLiveUpdate(
                current, requested, true, false, SwapchainImagePolicy::Automatic, false);
            expect(projection.restartRequired() && projection.frameGenerationModelPending &&
                projection.runtimeProfile.frame_generation_model == model && projection.runtimeProfile.base_fps_cap == 30,
                "Model changes wait for process restart; unrelated cap edits remain live");
            const auto plan = planProfileUpdate(current, requested, 2, true, false, true);
            expect(plan.decision.processRestartDeferred && !plan.decision.frameGenerationPrivateRebuild &&
                plan.appliedProfile.frame_generation_model == model,
                "A model change cannot rebuild or silently switch the active backend");
            expect(profileForExistingBackend(requested, current).frame_generation_model == model &&
                backendProfileChangePending(current, requested),
                "Natural swapchain recreation preserves selected model and pending state");
        }
        // The Lossless Scaling model is restart-bound with the backend, but
        // only matters while the Lossless Scaling backend is selected.
        ls::GameConf lsfg31;
        lsfg31.frame_generation_model = ls::FrameGenerationModel::LosslessScaling;
        auto next = lsfg31;
        next.lsfg_model = ls::LsfgModel::Lsfg40;
        next.base_fps_cap = 30;
        const auto projection = projectProcessStaticProfileForLiveUpdate(
            lsfg31, next, true, false, SwapchainImagePolicy::Automatic, false);
        expect(projection.frameGenerationModelPending &&
                projection.runtimeProfile.lsfg_model == ls::LsfgModel::Lsfg31 &&
                projection.runtimeProfile.base_fps_cap == 30,
            "An LSFG model change waits for process restart; unrelated cap edits remain live");
        const auto plan = planProfileUpdate(lsfg31, next, 2, true, false, true);
        expect(plan.decision.processRestartDeferred &&
                plan.appliedProfile.lsfg_model == ls::LsfgModel::Lsfg31 &&
                profileForExistingBackend(next, lsfg31).lsfg_model == ls::LsfgModel::Lsfg31 &&
                backendProfileChangePending(lsfg31, next),
            "An LSFG model change cannot switch the running Lossless Scaling model");
        auto makoFg = lsfg31;
        makoFg.frame_generation_model = ls::FrameGenerationModel::MakoFg;
        auto makoFgNext = makoFg;
        makoFgNext.lsfg_model = ls::LsfgModel::Lsfg40;
        expect(!projectProcessStaticProfileForLiveUpdate(makoFg, makoFgNext, true, false,
                    SwapchainImagePolicy::Automatic, false).frameGenerationModelPending &&
                !planProfileUpdate(makoFg, makoFgNext, 2, true, false, true).decision.processRestartDeferred &&
                !backendProfileChangePending(makoFg, makoFgNext),
            "An unused LSFG model choice never restarts MAKO FG");
        // LSFG 4.0 fell back at startup: the backend profile runs MAKO FG and
        // keeps the saved LSFG model. Asking for it again is not pending;
        // choosing LSFG 3.1 instead waits for a restart.
        auto fellBack = next;
        fellBack.frame_generation_model = ls::FrameGenerationModel::MakoFg;
        expect(!backendProfileChangePending(fellBack, next, ls::FrameGenerationModel::LosslessScaling),
            "The LSFG 4.0 that could not start stayed pending forever");
        auto chooseLsfg31 = next;
        chooseLsfg31.lsfg_model = ls::LsfgModel::Lsfg31;
        expect(backendProfileChangePending(fellBack, chooseLsfg31, ls::FrameGenerationModel::LosslessScaling),
            "LSFG 3.1 chosen after an LSFG 4.0 fallback was not retained as pending");
        expect(!ls::effectivePerformanceMode(next) && ls::effectivePerformanceMode([&] {
                auto performance = lsfg31;
                performance.performance_mode = true;
                return performance;
            }()),
            "Only LSFG 3.1 has the lighter Performance model");
    }

    {
        auto current=ls::GameConf{};
        current.frame_generation_model=ls::FrameGenerationModel::MakoFg;
        auto requested=current;requested.flow_scale=.75F;
        const auto plan=planProfileUpdate(current,requested,3,true,false,true);
        expect(plan.decision.frameGenerationPrivateRebuild && !plan.decision.processRestartDeferred,
            "MAKO FG Flow Scale rebuilds only the existing private resource boundary");
        auto modeRequest=current;modeRequest.mako_fg_mode=ls::MakoFgMode::Performance;
        const auto modePlan=planProfileUpdate(current,modeRequest,3,true,false,true);
        expect(modePlan.decision.frameGenerationPrivateRebuild && !modePlan.decision.processRestartDeferred &&
                modePlan.appliedProfile.mako_fg_mode==current.mako_fg_mode,
            "MAKO FG Mode rebuilds only the existing private resource boundary and applies at handoff");
        auto lsfg=current;lsfg.frame_generation_model=ls::FrameGenerationModel::LosslessScaling;
        auto lsfgRequest=lsfg;lsfgRequest.mako_fg_mode=ls::MakoFgMode::ExtraPerformance;
        expect(!planProfileUpdate(lsfg,lsfgRequest,3,true,false,true).decision.frameGenerationPrivateRebuild,
            "MAKO FG Mode leaves Lossless Scaling untouched");

        // Creation and live replacement open a context from these settings.
        const std::array<std::pair<ls::MakoFgMode,int>,4> periods{{{ls::MakoFgMode::Quality,1},
            {ls::MakoFgMode::Balanced,2},{ls::MakoFgMode::Performance,3},{ls::MakoFgMode::ExtraPerformance,4}}};
        for(const auto& [mode,period]:periods) {
            auto profile=current;profile.mako_fg_mode=mode;
            expect(frameGenerationContextSettings(profile).motionPeriod==period,
                "A MAKO FG context must open with its selected motion period");
            profile.frame_generation_model=ls::FrameGenerationModel::LosslessScaling;
            expect(frameGenerationContextSettings(profile).motionPeriod==1,
                "Lossless Scaling contexts must not inherit a saved MAKO FG Mode");
        }
        auto ultra=current;ultra.ultra_performance=true;ultra.mako_fg_mode=ls::MakoFgMode::Quality;
        expect(frameGenerationContextSettings(ultra).motionPeriod==3,
            "Ultra Performance must open at least the Performance motion period");
        expect(!(frameGenerationContextSettings(current)==frameGenerationContextSettings(modeRequest)),
            "A mode-only edit must not coalesce with a prepared context for another mode");
        // Both open paths pass the generation extent, so 4K MAKO FG contexts get
        // the 1440p-equivalent Flow Scale and smaller ones the profile value.
        auto flowProfile=current;flowProfile.frame_generation_model=ls::FrameGenerationModel::MakoFg;
        flowProfile.ultra_performance=false;flowProfile.flow_scale=0.8F;
        const auto at4k=frameGenerationContextSettings(flowProfile,3840,2160);
        expect(std::abs(at4k.flow-1.0F/ls::makoFgResolutionFlowScale(0.8F,3840,2160))<1e-5F &&
                at4k.motionPeriod==frameGenerationContextSettings(flowProfile).motionPeriod,
            "A 4K MAKO FG context opens at the resolution-relative Flow Scale and keeps its other settings");
        expect(frameGenerationContextSettings(flowProfile,2560,1440)==frameGenerationContextSettings(flowProfile),
            "A 1440p MAKO FG context opens at the profile's Flow Scale");
        flowProfile.frame_generation_model=ls::FrameGenerationModel::LosslessScaling;
        expect(frameGenerationContextSettings(flowProfile,3840,2160)==frameGenerationContextSettings(flowProfile),
            "A Lossless Scaling context keeps the profile's Flow Scale at 4K");

        // A committed context owns its mode; a later reload must find nothing left to do.
        auto committed=modePlan.appliedProfile;
        applyFrameGenerationResourceProfile(committed,modeRequest,modeRequest,std::nullopt);
        expect(committed.mako_fg_mode==modeRequest.mako_fg_mode,
            "A committed private context must apply its MAKO FG Mode");
        expect(!planProfileUpdate(committed,modeRequest,3,true,false,true).decision.frameGenerationPrivateRebuild,
            "A committed MAKO FG Mode must not request another private rebuild");

        // Boundaries that hold Flow Scale back hold the mode with it.
        expect(planProfileUpdate(current,modeRequest,3,true).appliedProfile.mako_fg_mode==current.mako_fg_mode,
            "A pending recreation must not rebuild the old context for a new mode");
        auto ultraRequest=modeRequest;ultraRequest.ultra_performance=true;
        expect(projectProcessStaticProfileForLiveUpdate(
                current, ultraRequest, true, false, SwapchainImagePolicy::Automatic, false)
                .runtimeProfile.mako_fg_mode==current.mako_fg_mode,
            "A pending Ultra Performance change must not partially mutate the backend");
        expect(planProfileUpdate(current,ultraRequest,3,true,false,true).appliedProfile.mako_fg_mode==
                current.mako_fg_mode,
            "A context must keep its mode while Ultra Performance waits for restart");
    }

    {
        ls::GameConf desktop;
        desktop.multiplier = 5;
        expect(sourceIntervalSpacingApplies(desktop, true, false, std::nullopt, false),
            "Desktop Fixed FIFO spaces outputs across the source interval");
        auto adaptive = desktop;
        adaptive.adaptive = true;
        expect(sourceIntervalSpacingApplies(adaptive, true, false, std::nullopt, false),
            "Desktop Adaptive FIFO spaces each frame's outputs");
        auto capped = desktop;
        capped.base_fps_cap = 30;
        capped.gpu_headroom_percent = 10;
        expect(sourceIntervalSpacingApplies(capped, true, false, std::nullopt, false),
            "Desktop caps cannot pace outputs without refresh feedback");
        expect(!sourceIntervalSpacingApplies(desktop, true, true, std::nullopt, false, false, true) &&
                !sourceIntervalSpacingApplies(desktop, true, true, 0, false, false, true),
            "Gamescope without a known refresh keeps its existing pacing paths");
        expect(sourceIntervalSpacingApplies(desktop, true, true, 120, false, false, true) &&
                sourceIntervalSpacingApplies(adaptive, true, false, 120, false, false, true),
            "Ordered Gamescope FIFO with refresh and completion times spaces a self-paced batch");
        expect(!sourceIntervalSpacingApplies(desktop, true, true, 120, false) &&
                !sourceIntervalSpacingApplies(adaptive, true, false, 120, false),
            "Gamescope without completion times cannot step outputs by whole refreshes");
        expect(!sourceIntervalSpacingApplies(desktop, true, true, 120, true, false, true) &&
                !sourceIntervalSpacingApplies(desktop, true, false, std::nullopt, true),
            "A compositor output clock keeps its own pacing owner");
        expect(!sourceIntervalSpacingApplies(adaptive, true, true, 120, false, true, true),
            "A Smooth Cadence FIFO handoff keeps FIFO as the pacing owner");
        expect(!sourceIntervalSpacingApplies(desktop, false, false, std::nullopt, false),
            "MAILBOX, IMMEDIATE and application-owned timing are not spaced");
        auto recovery = desktop;
        recovery.dynamic_cadence_recovery = true;
        expect(sourceIntervalSpacingApplies(recovery, true, false, std::nullopt, false) &&
                sourceIntervalSpacingApplies(recovery, true, true, 120, false, false, true),
            "Dynamic Cadence Recovery's unheld native probes cannot replace spacing");
        recovery.base_fps_cap = 30;
        expect(sourceIntervalSpacingApplies(recovery, true, false, std::nullopt, false),
            "A capped profile has no effective Dynamic Cadence Recovery");
        auto disabled = desktop;
        disabled.frame_generation_enabled = false;
        expect(!sourceIntervalSpacingApplies(disabled, true, false, std::nullopt, false),
            "Native presentation has nothing to space");
    }

    {
        ls::GameConf fixed;
        fixed.multiplier = 2;
        auto enabled = fixed;
        enabled.gpu_headroom_percent = 10;
        auto plan = planProfileUpdate(fixed, enabled, 2, true);
        expect(plan.decision.gpuHeadroomChanged && plan.decision.action == ProfileUpdateAction::ApplyLive &&
            !plan.decision.frameGenerationPrivateRebuild && !plan.decision.generationPolicyChanged,
            "Headroom is live without private resource or scheduler replacement");
        expect(profileUpdateInvalidatesTransientGenerationRecovery(plan.decision),
            "Headroom toggle starts a new source pacing episode");
        expect(baseCapPacesOutputs(enabled, 35, true, 90),
            "Fixed headroom participates in existing evenly spaced output preparation");
        expect(gamescopeBridgeOutputPolicy(enabled, 90, {}, 35).outputFps == 70,
            "Owned output clocks follow Fixed headroom's actual source cap");
        enabled.adaptive = true;
        enabled.target_fps = 90;
        expect(gamescopeBridgeOutputPolicy(enabled, 90, {}, 35).outputFps == 90,
            "Adaptive retains its generated output target");
        fixed.frame_generation_enabled = false;
        enabled = fixed;
        enabled.gpu_headroom_percent = 20;
        plan = planProfileUpdate(fixed, enabled, 2, true);
        expect(!plan.decision.gpuHeadroomChanged && plan.appliedProfile.gpu_headroom_percent == 20,
            "Headroom is saved dormant with Frame Generation disabled");
    }

    {
        using Q = ls::HdrQuality;
        struct QualityTransition {
            Q from;
            Q to;
            bool compactChanged;
            bool generationChanged;
        };
        for (const auto& row : {
                QualityTransition{Q::Quality, Q::Balanced, true, false},
                QualityTransition{Q::Balanced, Q::Quality, true, false},
                QualityTransition{Q::Balanced, Q::Performance, false, true},
                QualityTransition{Q::Performance, Q::Balanced, false, true},
                QualityTransition{Q::Quality, Q::Performance, true, true},
                QualityTransition{Q::Performance, Q::Quality, true, true},
                QualityTransition{Q::Balanced, Q::Balanced, false, false}}) {
            for (const bool hdr : {false, true}) {
                for (const bool internalResize : {false, true}) {
                    ls::GameConf current;
                    current.scaling_enabled = !internalResize;
                    current.hdr_quality = row.from;
                    auto requested = current;
                    requested.hdr_quality = row.to;
                    requested.base_fps_cap = 40;
                    const auto plan = planProfileUpdate(current, requested, 4,
                        true, true, true, true, false, false, 120, hdr,
                        hdr && row.generationChanged, internalResize);
                    expect(plan.decision.spatialScalingLiveRebuild == (hdr && row.compactChanged),
                        "HDR quality transitions rebuild only a changed scaler buffer format");
                    expect(plan.decision.frameGenerationPrivateRebuild == (hdr && row.generationChanged),
                        "Only Performance transitions change HDR10 generation resources");
                    expect(!plan.decision.swapchainRecreationDeferred &&
                            !plan.decision.processRestartDeferred &&
                            plan.appliedProfile.base_fps_cap == 40,
                        "HDR quality stays private and cannot block an independent cap edit");
                    expect(plan.appliedProfile.hdr_quality ==
                            (hdr && (row.compactChanged || row.generationChanged) ? row.from : row.to),
                        "HDR quality commits immediately only when no resource change is pending");
                }
            }
        }
    }
    {
        ls::GameConf full;
        full.scaling_enabled = false;
        full.scaling_method = ls::ScalingMethod::Mako;
        full.hdr_quality = ls::HdrQuality::Quality;
        auto compact = full;
        compact.hdr_quality = ls::HdrQuality::Performance;
        compact.scaling_method = ls::ScalingMethod::Ls1;
        compact.scaling_factor = 1.5F;
        compact.scaling_sharpness = 0.7F;
        compact.scaling_supersampling = true;
        compact.base_fps_cap = 40;
        auto update = planProfileUpdate(full, compact, 4, true, true,
            true, true, false, false, 120, true, true, true);
        expect(update.decision.spatialScalingLiveRebuild &&
                update.decision.frameGenerationPrivateRebuild &&
                !update.decision.swapchainRecreationDeferred &&
                update.appliedProfile.hdr_quality == ls::HdrQuality::Quality &&
                update.appliedProfile.base_fps_cap == 40 &&
                update.appliedProfile.scaling_method == compact.scaling_method &&
                update.appliedProfile.scaling_factor == compact.scaling_factor &&
                update.appliedProfile.scaling_supersampling &&
                update.appliedProfile.scaling_sharpness == compact.scaling_sharpness,
            "Internal HDR resize rebuilds precision while retaining dormant scaler choices and live caps");
        for (const bool hdr : {false, true}) {
            update = planProfileUpdate(full, compact, 4, false, false,
                false, true, false, false, 120, hdr, false, true);
            expect(!update.decision.spatialScalingLiveRebuild &&
                    update.appliedProfile.hdr_quality == ls::HdrQuality::Performance,
                "An inactive internal resize cannot allocate resources for a precision edit");
        }
        update = planProfileUpdate(compact, full, 4, true, true,
            true, true, false, false, 120, true, true, true);
        expect(update.decision.spatialScalingLiveRebuild &&
                update.appliedProfile.hdr_quality == ls::HdrQuality::Performance,
            "Internal HDR resize can return to full precision through the same drain");
        update = planProfileUpdate(compact, compact, 4, true, true,
            true, true, false, false, 120, true, false, true);
        expect(!update.decision.spatialScalingLiveRebuild &&
                !update.decision.frameGenerationPrivateRebuild,
            "Settled internal precision performs no resource rebuild");
    }
    {
        ls::GameConf full;
        full.hdr_quality = ls::HdrQuality::Quality;
        full.scaling_enabled = true;
        auto compact = full;
        compact.hdr_quality = ls::HdrQuality::Performance;
        auto update = planProfileUpdate(full, compact, 4, true, true,
            true, true, false, false, 120, true);
        expect(update.decision.spatialScalingLiveRebuild &&
                !update.decision.frameGenerationPrivateRebuild &&
                !update.decision.swapchainRecreationDeferred &&
                update.appliedProfile.hdr_quality == ls::HdrQuality::Quality,
            "HDR precision prepares a private scaler without changing FG or applying before drain");
        compact.base_fps_cap = 40;
        update = planProfileUpdate(full, compact, 4, true, true,
            true, true, false, false, 120, true);
        expect(update.appliedProfile.base_fps_cap == 40 &&
                update.appliedProfile.hdr_quality == ls::HdrQuality::Quality,
            "HDR precision must not block an independent live cap edit");
        update = planProfileUpdate(full, compact, 4, true, true,
            true, true, false, false, 120, false);
        expect(!update.decision.spatialScalingLiveRebuild &&
                update.appliedProfile.hdr_quality == ls::HdrQuality::Performance,
            "SDR precision edits stay dormant without rebuilding the scaler");
        update = planProfileUpdate(full, compact, 4, true, false,
            true, true, false, false, 120, true);
        expect(!update.decision.spatialScalingLiveRebuild &&
                update.appliedProfile.hdr_quality == ls::HdrQuality::Performance,
            "Shader-only HDR precision does not allocate a scaler");
        update = planProfileUpdate(compact, full, 4, true, true,
            true, true, false, false, 120, true);
        expect(update.decision.spatialScalingLiveRebuild &&
                update.appliedProfile.hdr_quality == ls::HdrQuality::Performance,
            "Returning to full precision uses the same private drain boundary");
        compact.scaling_factor = full.scaling_factor + 0.25F;
        compact.scaling_supersampling = !full.scaling_supersampling;
        update = planProfileUpdate(full, compact, 4, true, true,
            true, true, true, true, 120, true);
        expect(update.decision.spatialScalingLiveRebuild &&
                update.appliedProfile.scaling_factor == compact.scaling_factor &&
                update.appliedProfile.scaling_supersampling == compact.scaling_supersampling &&
                update.appliedProfile.hdr_quality == ls::HdrQuality::Quality,
            "Extent-neutral edits apply independently of a private precision rebuild");
        auto committed = update.appliedProfile;
        committed.hdr_quality = compact.hdr_quality;
        update = planProfileUpdate(committed, compact, 4, true, true,
            true, true, true, true, 120, true);
        expect(!update.decision.spatialScalingLiveRebuild &&
                !update.decision.swapchainRecreationDeferred,
            "Committed precision and extent-neutral edits must not rebuild repeatedly");
        update = planProfileUpdate(full, compact, 4, true, true,
            true, true, false, false, 120, true);
        expect(!update.decision.spatialScalingLiveRebuild &&
                update.decision.swapchainRecreationDeferred &&
                update.appliedProfile.scaling_factor == full.scaling_factor &&
                update.appliedProfile.hdr_quality == ls::HdrQuality::Quality,
            "Precision cannot bypass a real extent change that needs recreation");
    }
    {
        ls::GameConf full;
        full.hdr_quality = ls::HdrQuality::Quality;
        auto compact = full;
        compact.hdr_quality = ls::HdrQuality::Performance;
        auto plan = planProfileUpdate(full, compact, 4, true, false,
            true, true, false, false, 120, true, true);
        expect(plan.decision.frameGenerationPrivateRebuild &&
                plan.appliedProfile.hdr_quality == ls::HdrQuality::Quality &&
                !plan.decision.swapchainRecreationDeferred,
            "HDR10 FG precision waits for private resources without recreating WSI");
        plan = planProfileUpdate(full, compact, 4, true, false,
            false, true, false, false, 120, true, true);
        expect(plan.decision.swapchainRecreationDeferred &&
                plan.appliedProfile.hdr_quality == ls::HdrQuality::Quality,
            "Unavailable private replacement must not pretend precision applied");
        full.scaling_enabled = compact.scaling_enabled = true;
        plan = planProfileUpdate(full, compact, 4, true, true,
            true, true, false, false, 120, true, true);
        expect(plan.decision.spatialScalingLiveRebuild && plan.decision.frameGenerationPrivateRebuild,
            "Both HDR10 resource owners must prepare their precision change");
        // The scaler may finish first. Track FG against its committed resource
        // setting, not the profile value already applied by the scaler.
        compact.base_fps_cap = 40;
        plan = planProfileUpdate(compact, compact, 4, true, true,
            true, true, false, false, 120, true, true);
        expect(plan.decision.frameGenerationPrivateRebuild &&
                !plan.decision.spatialScalingLiveRebuild && plan.appliedProfile.base_fps_cap == 40,
            "An independent edit cannot cancel FG precision after the scaler commits");
        plan = planProfileUpdate(full, full, 4, true, true,
            true, true, false, false, 120, true, true);
        expect(plan.decision.frameGenerationPrivateRebuild,
            "Reverting after FG commits must restore FG even if scaler never committed");
        plan = planProfileUpdate(compact, compact, 4, true, true,
            true, true, false, false, 120, true, false);
        expect(!plan.decision.frameGenerationPrivateRebuild && !plan.decision.spatialScalingLiveRebuild,
            "Repeated settled HDR precision requests must allocate nothing");
    }
    const auto resolveDisplayTarget = [](const ls::GameConf& applied,
            const ls::GameConf& requested, std::optional<uint32_t> refresh) {
        return planProfileUpdate(applied, requested, 3, true, false,
            false, true, false, false, refresh);
    };
    auto savedTarget = adaptiveProfile();
    expect(resolveDisplayTarget(savedTarget, savedTarget, 60)
                .appliedProfile.target_fps == 90,
        "Refresh targeting must default off and preserve existing targets");
    auto automaticTarget = savedTarget;
    automaticTarget.adaptive_target_refresh_rate = true;
    auto displayApplied = savedTarget;
    for (const auto refresh : {90U, 60U, 100U, 144U, 360U, 5U, 2000U}) {
        const auto plan = resolveDisplayTarget(displayApplied, automaticTarget, refresh);
        const auto target = std::clamp(refresh,
            ls::GameConfLimits::minimumTargetFps,
            ls::GameConfLimits::maximumTargetFps);
        expect(plan.appliedProfile.target_fps == target &&
                plan.appliedProfile.adaptive_target_refresh_rate &&
                !plan.decision.swapchainRecreationDeferred &&
                !plan.decision.processRestartDeferred,
            "Display transitions must apply a bounded target without rebuilding resources");
        expect(plan.decision.generationPolicyChanged ==
                (displayApplied.target_fps != target),
            "Display transitions must reset Fractional scheduling only when the target changes");
        displayApplied = plan.appliedProfile;
        expect(generationSchedulerPolicy(displayApplied, refresh)->targetFps == target,
            "Scheduler policy must consume the applied display target");
        auto steady = displayApplied;
        steady.adaptive_auto_base_fps_cap = true;
        expect(effectiveBaseFpsCap(steady) == std::max(adaptiveMinimumBaseFps, target / 2.0),
            "Steady's automatic cap must track the applied display target");
        auto fractional = displayApplied;
        fractional.adaptive_fractional_real_frame_priority =
            ls::AdaptiveFractionalRealFramePriority::High;
        expect(effectiveBaseFpsCap(fractional) == target * 3.0 / 4.0,
            "Fractional real-frame priority must track the applied display target");
    }
    for (const auto missing : {std::optional<uint32_t>{}, std::optional<uint32_t>{0}}) {
        const auto plan = resolveDisplayTarget(displayApplied, automaticTarget, missing);
        expect(plan.appliedProfile.target_fps == 90 &&
                plan.decision.generationPolicyChanged,
            "Missing or zero refresh must restore the saved fallback live");
    }
    automaticTarget.target_fps = 120;
    const auto changedFallback = resolveDisplayTarget(displayApplied, automaticTarget, 100);
    expect(changedFallback.appliedProfile.target_fps == 100 &&
            automaticTarget.target_fps == 120,
        "Display targeting must never overwrite the requested manual fallback");
    const auto repeated = resolveDisplayTarget(changedFallback.appliedProfile, automaticTarget, 100);
    expect(repeated.decision.action == ProfileUpdateAction::NoRuntimeChange,
        "Repeated profile reads must retain the resolved target without resetting policy");
    automaticTarget.adaptive_target_refresh_rate = false;
    expect(resolveDisplayTarget(changedFallback.appliedProfile, automaticTarget, 100)
                .appliedProfile.target_fps == 120,
        "Disabling display targeting must restore the saved manual target");
    automaticTarget.adaptive_target_refresh_rate = true;
    automaticTarget.adaptive = false;
    expect(resolveDisplayTarget(savedTarget, automaticTarget, 60)
                .appliedProfile.target_fps == 120,
        "Fixed mode must ignore the dormant Adaptive refresh choice");

    auto fixedBeforeGrowth = automaticTarget;
    auto adaptiveAfterGrowth = fixedBeforeGrowth;
    adaptiveAfterGrowth.adaptive = true;
    adaptiveAfterGrowth.adaptive_max_multiplier = 5;
    const auto pendingGrowth = planProfileUpdate(
        fixedBeforeGrowth, adaptiveAfterGrowth, 2, true, false,
        true, true, false, false, 60
    );
    expect(pendingGrowth.decision.frameGenerationPrivateRebuild &&
            !pendingGrowth.appliedProfile.adaptive &&
            pendingGrowth.appliedProfile.target_fps == 120,
        "Private growth must retain Fixed policy until resources commit");
    for (const auto refresh : {std::optional<uint32_t>{60},
            std::optional<uint32_t>{144}, std::optional<uint32_t>{0},
            std::optional<uint32_t>{}}) {
        auto committed = pendingGrowth.appliedProfile;
        applyFrameGenerationResourceProfile(
            committed, adaptiveAfterGrowth, adaptiveAfterGrowth, refresh
        );
        const auto target = refresh && *refresh ? *refresh : 120U;
        expect(committed.adaptive && committed.target_fps == target &&
                generationSchedulerPolicy(committed, refresh)->targetFps == target,
            "Private commit must resolve the new Adaptive policy from current refresh");
        committed.adaptive_auto_base_fps_cap = true;
        expect(effectiveBaseFpsCap(committed) == target / 2.0,
            "Private commit must align Steady caps with the resolved target");
    }
    auto latestTarget = adaptiveAfterGrowth;
    latestTarget.target_fps = 165;
    latestTarget.adaptive_target_refresh_rate = false;
    auto liveWhilePreparing = pendingGrowth.appliedProfile;
    liveWhilePreparing.adaptive_target_refresh_rate = false;
    liveWhilePreparing.base_fps_cap = 40;
    applyFrameGenerationResourceProfile(
        liveWhilePreparing, adaptiveAfterGrowth, latestTarget, 60
    );
    expect(liveWhilePreparing.target_fps == 165 &&
            !liveWhilePreparing.adaptive_target_refresh_rate &&
            liveWhilePreparing.base_fps_cap == 40,
        "Resource commit must preserve newer live edits and use the latest fallback");
    latestTarget.adaptive_target_refresh_rate = true;
    liveWhilePreparing.adaptive_target_refresh_rate = true;
    applyFrameGenerationResourceProfile(
        liveWhilePreparing, fixedBeforeGrowth, latestTarget, 60
    );
    expect(!liveWhilePreparing.adaptive && liveWhilePreparing.target_fps == 165,
        "A private commit back to Fixed must restore the latest saved fallback");

    auto fractionalPacing = adaptiveProfile();
    fractionalPacing.frame_generation_provisioned = true;
    for (const bool smooth : {false, true}) {
        fractionalPacing.adaptive_stable_cadence = smooth;
        expect(baseCapPacesOutputs(fractionalPacing, 60.0, true),
            "Fractional source-cap slack must be usable with either Smooth Cadence setting");
        fractionalPacing.adaptive = false;
        expect(!baseCapPacesOutputs(fractionalPacing, 60.0, true),
            "uncapped Fixed must retain its original source pacing");
        fractionalPacing.adaptive = true;
        fractionalPacing.adaptive_auto_base_fps_cap = true;
        expect(!baseCapPacesOutputs(fractionalPacing, 45.0, true) &&
                !baseCapPacesOutputs(fractionalPacing, 45.0, true, 90) &&
                !baseCapPacesOutputs(fractionalPacing, 45.0, true, 60),
            "automatic caps must preserve target-matched FIFO and unknown-refresh pacing");
        expect(baseCapPacesOutputs(fractionalPacing, 45.0, true, 120),
            "below-refresh automatic caps must space their existing generated outputs");
        expect(baseCapPacesOutputs(fractionalPacing, 45.0, true, 90, true),
            "compositor-owned timing must prepare inside a target-matched automatic cap");
        expect(!baseCapPacesOutputs(fractionalPacing, 45.0, false, 90, true) &&
                !baseCapPacesOutputs(fractionalPacing, 45.0, true, {}, true) &&
                !baseCapPacesOutputs(fractionalPacing, 45.0, true, 60, true),
            "timed preparation bypassed transport, refresh or output-ceiling guards");
        fractionalPacing.adaptive_auto_base_fps_cap = false;
    }
    expect(!baseCapPacesOutputs(fractionalPacing, 60.0, false) &&
            !baseCapPacesOutputs(fractionalPacing, 0.0, true) &&
            !baseCapPacesOutputs(fractionalPacing, 90.0, true) &&
            !baseCapPacesOutputs(fractionalPacing, 120.0, true),
        "Fractional output pacing must not invent a source cap or override another transport");
    fractionalPacing.frame_generation_enabled = false;
    expect(!baseCapPacesOutputs(fractionalPacing, 60.0, true),
        "disabled generation must not defer its source cap");
    fractionalPacing.frame_generation_enabled = true;
    fractionalPacing.frame_generation_provisioned = false;
    expect(!baseCapPacesOutputs(fractionalPacing, 60.0, true),
        "unprovisioned generation must not defer its source cap");
    auto cappedFixedPacing = adaptiveProfile();
    cappedFixedPacing.frame_generation_provisioned = true;
    cappedFixedPacing.adaptive = false;
    for (const bool smooth : {false, true}) {
        cappedFixedPacing.adaptive_stable_cadence = smooth;
        for (const int multiplier : {2, 3, 4, 5}) {
            cappedFixedPacing.multiplier = multiplier;
            cappedFixedPacing.base_fps_cap = 120 / multiplier;
            for (const int target : {30, 120, 240}) {
                cappedFixedPacing.target_fps = target;
                expect(baseCapPacesOutputs(cappedFixedPacing,
                        cappedFixedPacing.base_fps_cap, true, 120),
                    "capped Fixed output pacing must not depend on the Adaptive target");
            }
        }
    }
    cappedFixedPacing.multiplier = 2;
    cappedFixedPacing.base_fps_cap = 30;
    expect(baseCapPacesOutputs(cappedFixedPacing, 30., true, 120),
        "below-refresh Fixed must use its existing source-cap slack");
    expect(!baseCapPacesOutputs(cappedFixedPacing, 30., false, 120) &&
            !baseCapPacesOutputs(cappedFixedPacing, 30., true) &&
            !baseCapPacesOutputs(cappedFixedPacing, 30., true, 50) &&
            !baseCapPacesOutputs(cappedFixedPacing, 0., true, 120),
        "Fixed output pacing must preserve transport, refresh and source-cap guards");
    for (const double invalid : {-1., std::numeric_limits<double>::infinity(),
            std::numeric_limits<double>::quiet_NaN()}) {
        expect(!baseCapPacesOutputs(cappedFixedPacing, invalid, true, 120),
            "invalid Fixed source rates must not acquire output pacing");
    }
    for (const int multiplier : {0, 1, 6}) {
        cappedFixedPacing.multiplier = multiplier;
        expect(!baseCapPacesOutputs(cappedFixedPacing, 30., true, 240),
            "unsupported Fixed batches must not acquire output pacing");
    }
    cappedFixedPacing.multiplier = 2;
    cappedFixedPacing.dynamic_cadence_recovery = true;
    expect(!baseCapPacesOutputs(cappedFixedPacing, 30., true, 120),
        "Fixed recovery must retain its own timing boundary");
    cappedFixedPacing.dynamic_cadence_recovery = false;
    cappedFixedPacing.frame_generation_enabled = false;
    expect(!baseCapPacesOutputs(cappedFixedPacing, 30., true, 120),
        "disabled Fixed generation must not acquire output pacing");
    cappedFixedPacing.frame_generation_enabled = true;
    cappedFixedPacing.frame_generation_refresh_threshold = 120;
    expect(!baseCapPacesOutputs(cappedFixedPacing, 30., true, 120),
        "refresh-paused Fixed generation must not acquire output pacing");
    auto bridgeProfile = ls::GameConf{};
    bridgeProfile.frame_generation_provisioned = true;
    bridgeProfile.frame_generation_enabled = true;
    bridgeProfile.adaptive = true;
    bridgeProfile.target_fps = 90;
    expect(gamescopeBridgeOutputPolicy(bridgeProfile, 120).outputFps == 90 &&
            gamescopeBridgeOutputPolicy(bridgeProfile, 60).outputFps == 60 &&
            gamescopeBridgeOutputPolicy(bridgeProfile, 120).generatedTimeline,
        "bridge must respect Adaptive target and display ceiling");
    bridgeProfile.adaptive_auto_base_fps_cap = false;
    bridgeProfile.adaptive_fractional_real_frame_priority =
        ls::AdaptiveFractionalRealFramePriority::Auto;
    bridgeProfile.base_fps_cap = 0;
    AdaptiveSchedulerSnapshot nativeScheduler{
        .phase = AdaptiveSchedulerPhase::NearTargetNative,
        .nearTargetNativePreference = true,
    };
    const auto nativeOutput = gamescopeBridgeOutputPolicy(
        bridgeProfile, 120, nativeScheduler);
    expect(nativeOutput.outputFps == 120 && !nativeOutput.generatedTimeline &&
            gamescopeBridgeOutputPolicy(bridgeProfile, 60, nativeScheduler).outputFps == 60,
        "qualified native Automatic must release target and generated lead within refresh");
    auto exitingNative = nativeScheduler;
    exitingNative.nearTargetNativeExitPending = true;
    const auto exitOutput = gamescopeBridgeOutputPolicy(bridgeProfile, 120, exitingNative);
    expect(exitOutput.outputFps == 90 && exitOutput.generatedTimeline,
        "a held native exit must rebuild the generated timeline before generation resumes");
    for (const auto phase : {AdaptiveSchedulerPhase::Uninitialized,
            AdaptiveSchedulerPhase::HistoryWarmup, AdaptiveSchedulerPhase::Stabilizing,
            AdaptiveSchedulerPhase::DiscontinuityRecovery,
            AdaptiveSchedulerPhase::RescueMeasurement, AdaptiveSchedulerPhase::RearmCooldown,
            AdaptiveSchedulerPhase::RampEvaluation, AdaptiveSchedulerPhase::StableCadence,
            AdaptiveSchedulerPhase::Active, AdaptiveSchedulerPhase::NativeCadenceProbe}) {
        auto temporaryNative = nativeScheduler;
        temporaryNative.phase = phase;
        const auto output = gamescopeBridgeOutputPolicy(bridgeProfile, 120, temporaryNative);
        expect(output.outputFps == 90 && output.generatedTimeline,
            "unqualified or temporary native turns must retain generated timing");
    }
    for (const auto priority : {ls::AdaptiveFractionalRealFramePriority::Low,
            ls::AdaptiveFractionalRealFramePriority::Medium,
            ls::AdaptiveFractionalRealFramePriority::High,
            ls::AdaptiveFractionalRealFramePriority::VeryHigh}) {
        bridgeProfile.adaptive_fractional_real_frame_priority = priority;
        const auto output = gamescopeBridgeOutputPolicy(bridgeProfile, 120, nativeScheduler);
        expect(output.outputFps == 90 && output.generatedTimeline,
            "native preference must not override explicit Fractional priorities");
    }
    bridgeProfile.adaptive_fractional_real_frame_priority =
        ls::AdaptiveFractionalRealFramePriority::Auto;
    for (const uint32_t cap : {90U, 100U, 144U}) {
        bridgeProfile.base_fps_cap = cap;
        const auto output = gamescopeBridgeOutputPolicy(bridgeProfile, 120, nativeScheduler);
        expect(output.outputFps == 120 && !output.generatedTimeline &&
                effectiveBaseFpsCap(bridgeProfile, nativeScheduler, 120) == cap,
            "target-capable manual caps must release native output timing without releasing the cap");
        const auto unqualified = gamescopeBridgeOutputPolicy(bridgeProfile, 120);
        expect(unqualified.outputFps == 90 && unqualified.generatedTimeline,
            "a high manual cap must still require qualified native cadence");
    }
    for (const uint32_t cap : {45U, 89U}) {
        bridgeProfile.base_fps_cap = cap;
        const auto output = gamescopeBridgeOutputPolicy(bridgeProfile, 120, nativeScheduler);
        expect(output.outputFps == 90 && output.generatedTimeline,
            "a cap changed below target must restore generated timing despite an old native snapshot");
    }
    bridgeProfile.base_fps_cap = 0;
    bridgeProfile.adaptive_auto_base_fps_cap = true;
    expect(gamescopeBridgeOutputPolicy(bridgeProfile, 120, nativeScheduler).outputFps == 90,
        "Steady Adaptive must retain its existing output policy");
    bridgeProfile.adaptive = false;
    bridgeProfile.multiplier = 3;
    bridgeProfile.base_fps_cap = 30;
    expect(gamescopeBridgeOutputPolicy(bridgeProfile, 120, nativeScheduler).outputFps == 90,
        "bridge must retain exact Fixed below-refresh output");
    bridgeProfile.base_fps_cap = 0;
    expect(gamescopeBridgeOutputPolicy(bridgeProfile, 144).outputFps == 144,
        "uncapped Fixed must follow refresh without borrowing Adaptive target");
    bridgeProfile.frame_generation_enabled = false;
    bridgeProfile.adaptive = true;
    bridgeProfile.target_fps = 30;
    expect(gamescopeBridgeOutputPolicy(bridgeProfile, 120).outputFps == 120 &&
            !gamescopeBridgeOutputPolicy(bridgeProfile, 120).generatedTimeline,
        "live disabled generation must release its output ceiling");
    bridgeProfile.frame_generation_enabled = true;
    bridgeProfile.frame_generation_refresh_threshold = 60;
    expect(!gamescopeBridgeOutputPolicy(bridgeProfile, 60).generatedTimeline &&
            gamescopeBridgeOutputPolicy(bridgeProfile, std::nullopt).generatedTimeline,
        "refresh guards must preserve disabled and unavailable-feedback policy");
    GenerationPolicyResetGate resetGate;
    // The existing source-cap transition must rebuild native eligibility in
    // both directions; no separate live-update or cap owner is needed.
    auto belowTargetCap = adaptiveProfile();
    belowTargetCap.frame_generation_provisioned = true;
    belowTargetCap.target_fps = 60;
    belowTargetCap.base_fps_cap = 30;
    auto aboveTargetCap = belowTargetCap;
    aboveTargetCap.base_fps_cap = 90;
    for (const bool allowNative : {false, true}) {
        const auto changedCap = planProfileUpdate(
            allowNative ? belowTargetCap : aboveTargetCap,
            allowNative ? aboveTargetCap : belowTargetCap, 4, true);
        expect(changedCap.decision.baseFpsCapChanged &&
                generationSchedulerPolicy(changedCap.appliedProfile, 90)->
                    qualifyTargetNativeCadence == allowNative,
            "live cap changes must rebuild the scheduler with the new native eligibility");
    }
    belowTargetCap.frame_generation_enabled = false;
    aboveTargetCap.frame_generation_enabled = false;
    const auto dormantNativeOwnership = planProfileUpdate(
        belowTargetCap, aboveTargetCap, 4, true);
    expect(dormantNativeOwnership.decision.action == ProfileUpdateAction::NoRuntimeChange,
        "disabled generation must leave native qualification edits dormant");
    expect(!resetGate.pending() && !resetGate.consumeOnResume(),
        "A fresh policy-reset gate must not invent deferred work");
    expect(!resetGate.request(true) && resetGate.pending() &&
            !resetGate.request(true) && resetGate.pending(),
        "Steam-menu policy edits must coalesce behind one deferred reset");
    expect(resetGate.consumeOnResume() && !resetGate.pending() &&
            !resetGate.consumeOnResume(),
        "Gameplay return must consume a deferred reset exactly once");
    expect(!resetGate.request(true) && resetGate.request(false) &&
            !resetGate.pending(),
        "An immediate gameplay update must subsume older deferred work");
    expect(!resetGate.request(true),
        "The cancellation precondition must create deferred work");
    resetGate.cancel();
    expect(!resetGate.pending() && !resetGate.consumeOnResume(),
        "Disabling scheduling must cancel a deferred reset");

    expect(!profileUpdateInvalidatesTransientGenerationRecovery({}) &&
            profileUpdateInvalidatesTransientGenerationRecovery({
                .generationPolicyChanged = true,
            }) &&
            profileUpdateInvalidatesTransientGenerationRecovery({
                .generationModeChanged = true,
            }) &&
            profileUpdateInvalidatesTransientGenerationRecovery({
                .fixedMultiplierChanged = true,
            }) &&
            profileUpdateInvalidatesTransientGenerationRecovery({
                .baseFpsCapChanged = true,
            }) &&
            !profileUpdateInvalidatesTransientGenerationRecovery({
                .dynamicCadenceProbeIntervalChanged = true,
            }),
        "Only workload-shaping live policy changes must invalidate transient recovery");

    const auto current = adaptiveProfile();
    auto staticRequest = current;
    staticRequest.gpu = "1002:744c";
    staticRequest.ultra_performance = true;
    staticRequest.flow_scale = ls::GameConfDefaults::ultraPerformanceFlowScale;
    staticRequest.performance_mode = true;
    staticRequest.target_fps = 120;
    staticRequest.frame_generation_provisioned = false;
    staticRequest.swapchain_image_count_compatibility = true;
    staticRequest.mailbox_presentation_compatibility = true;
    const auto staticProjection = projectProcessStaticProfileForLiveUpdate(
        current, staticRequest, current.frame_generation_provisioned,
        current.scaling_enabled,
        swapchainImagePolicy(current),
        current.mailbox_presentation_compatibility
    );
    expect(staticProjection.restartRequired() &&
            staticProjection.gpuSelectionPending &&
            staticProjection.frameGenerationProvisioningPending &&
            staticProjection.ultraPerformancePending &&
            staticProjection.swapchainImageCountCompatibilityPending &&
            staticProjection.mailboxPresentationCompatibilityPending &&
            staticProjection.runtimeProfile.gpu == current.gpu &&
            staticProjection.runtimeProfile.frame_generation_provisioned ==
                current.frame_generation_provisioned &&
            staticProjection.runtimeProfile.ultra_performance ==
                current.ultra_performance &&
            staticProjection.runtimeProfile.flow_scale == current.flow_scale &&
            staticProjection.runtimeProfile.performance_mode ==
                current.performance_mode &&
            staticProjection.runtimeProfile
                .swapchain_image_count_compatibility ==
                    current.swapchain_image_count_compatibility &&
            staticProjection.runtimeProfile
                .mailbox_presentation_compatibility ==
                    current.mailbox_presentation_compatibility &&
            staticProjection.runtimeProfile.target_fps == 120,
        "Process-static projection must retain construction fields and apply live policy");
    for (const bool parent : {false, true}) {
        for (const bool extra : {false, true}) {
            ls::GameConf startup;
            startup.swapchain_image_count_compatibility = parent;
            startup.extra_swapchain_image = extra;
            auto request = startup;
            request.extra_swapchain_image = !extra;
            request.base_fps_cap = 30;
            const auto projected = projectProcessStaticProfileForLiveUpdate(
                startup, request, true, false, swapchainImagePolicy(startup), false);
            expect(projected.restartRequired() == parent &&
                    projected.swapchainImageCountCompatibilityPending == parent &&
                    swapchainImagePolicy(projected.runtimeProfile) == swapchainImagePolicy(startup) &&
                    projected.runtimeProfile.base_fps_cap == 30,
                "Only an enabled parent makes the extra image restart-bound, and caps stay live");
        }
    }
    auto scalingEngineRequest = current;
    scalingEngineRequest.scaling_enabled = !current.scaling_enabled;
    scalingEngineRequest.scaling_method = ls::ScalingMethod::Native;
    const auto scalingEngineProjection =
        projectProcessStaticProfileForLiveUpdate(
            current, scalingEngineRequest,
            current.frame_generation_provisioned, current.scaling_enabled,
            swapchainImagePolicy(current),
            current.mailbox_presentation_compatibility
        );
    expect(scalingEngineProjection.restartRequired() &&
            scalingEngineProjection.scalingEnginePending &&
            scalingEngineProjection.runtimeProfile.scaling_enabled ==
                current.scaling_enabled &&
            scalingEngineProjection.runtimeProfile.scaling_method ==
                ls::ScalingMethod::Native,
        "Scaling Engine provisioning must wait for restart while method selection remains live");
    auto scalingOnlyCurrent = current;
    scalingOnlyCurrent.frame_generation_enabled = false;
    const auto liveEnableProjection = projectProcessStaticProfileForLiveUpdate(
        scalingOnlyCurrent, current,
        scalingOnlyCurrent.frame_generation_provisioned,
        scalingOnlyCurrent.scaling_enabled,
        swapchainImagePolicy(scalingOnlyCurrent),
        scalingOnlyCurrent.mailbox_presentation_compatibility
    );
    expect(!liveEnableProjection.restartRequired() &&
            liveEnableProjection.runtimeProfile.frame_generation_enabled,
        "A matched process must preserve live Frame Generation enablement");

    auto backendProfile = current;
    backendProfile.gpu = "1002:164e";
    auto requestedBackendProfile = current;
    requestedBackendProfile.gpu = "1002:15bf";
    const auto existingBackendProfile = profileForExistingBackend(
        requestedBackendProfile, backendProfile
    );
    expect(existingBackendProfile.gpu == backendProfile.gpu,
        "A swapchain recreation lost the process-wide backend GPU identity");

    const ls::GlobalConf backendGlobal{
        .dll = "/first/Lossless.dll",
        .allow_fp16 = true,
    };
    auto requestedGlobal = backendGlobal;
    requestedGlobal.allow_fp16 = false;
    expect(backendGlobalChangePending(backendGlobal, requestedGlobal),
        "A process-static global change was not retained as pending");
    expect(!backendGlobalChangePending(backendGlobal, backendGlobal) &&
            !backendGlobalChangePending(std::nullopt, requestedGlobal),
        "An applied or not-yet-constructed backend was marked pending");
    expect(backendProfileChangePending(
            backendProfile, requestedBackendProfile),
        "A process-static profile change was not retained as pending");
    expect(!backendProfileChangePending(backendProfile, backendProfile) &&
            !backendProfileChangePending(
                std::nullopt, requestedBackendProfile),
        "An applied or not-yet-constructed profile was marked pending");
    {
        auto makoFgBackend = backendProfile;
        makoFgBackend.frame_generation_model = ls::FrameGenerationModel::MakoFg;
        auto savedLsfg = makoFgBackend;
        savedLsfg.frame_generation_model =
            ls::FrameGenerationModel::LosslessScaling;
        expect(backendProfileChangePending(
                std::optional{makoFgBackend}, savedLsfg),
            "A model chosen after startup was not retained as pending");
        expect(!backendProfileChangePending(
                std::optional{makoFgBackend}, savedLsfg,
                ls::FrameGenerationModel::LosslessScaling),
            "A saved model that fell back at startup stayed pending forever");
    }

    expect(effectiveFrameGenerationEnabled(current, std::nullopt) &&
            effectiveFrameGenerationEnabled(current, 60),
        "An unset refresh threshold must preserve configured frame generation");
    auto refreshGuarded = current;
    refreshGuarded.frame_generation_refresh_threshold = 60;
    expect(effectiveFrameGenerationEnabled(refreshGuarded, std::nullopt),
        "Missing Gamescope refresh feedback must fail open");
    expect(!effectiveFrameGenerationEnabled(refreshGuarded, 40) &&
            !effectiveFrameGenerationEnabled(refreshGuarded, 60) &&
            effectiveFrameGenerationEnabled(refreshGuarded, 61),
        "The display guard must pause at or below its configured threshold");
    refreshGuarded.frame_generation_refresh_threshold = 130;
    expect(!effectiveFrameGenerationEnabled(refreshGuarded, 120) &&
            !effectiveFrameGenerationEnabled(refreshGuarded, 130) &&
            effectiveFrameGenerationEnabled(refreshGuarded, 165),
        "A custom threshold must support high-refresh display transitions");
    auto manuallyDisabledRefreshGuard = refreshGuarded;
    manuallyDisabledRefreshGuard.frame_generation_enabled = false;
    expect(!effectiveFrameGenerationEnabled(
            manuallyDisabledRefreshGuard, std::nullopt),
        "Missing refresh feedback must not override the live off switch");
    auto decision = classifyProfileUpdate(current, refreshGuarded, 3, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.refreshRateThresholdChanged,
        "Refresh threshold changes must apply live");

    struct RefreshGuardCapMode {
        bool adaptive;
        bool steady;
        ls::AdaptiveFractionalRealFramePriority priority;
        std::optional<double> generatedCap;
    };
    using Priority = ls::AdaptiveFractionalRealFramePriority;
    const RefreshGuardCapMode refreshGuardCapModes[]{
        {false, false, Priority::Auto, std::nullopt},
        {true, false, Priority::Auto, std::nullopt},
        {true, true, Priority::Auto, 45.0},
        {true, false, Priority::Low, 54.0},
        {true, false, Priority::Medium, 60.0},
        {true, false, Priority::High, 67.5},
        {true, false, Priority::VeryHigh, 72.0},
    };
    const AdaptiveSchedulerSnapshot staleCapRelease{
        .automaticBaseCapSuppressed = true,
    };
    const AdaptiveSchedulerSnapshot refreshGuardCadence{
        .phase = AdaptiveSchedulerPhase::StableCadence,
        .generationLimit = 1,
        .validatedGenerationLimit = 1,
        .stableCadenceLimit = 1,
        .stableCadenceEvaluationActive = false,
        .smoothedBaseFps = 30.0,
    };
    const GamescopePresentationFeedback refreshGuardVrr{
        .vrrEnabled = true,
        .vrrCapable = true,
        .vrrActive = true,
    };
    for (const auto manualCap : {0U, 40U}) {
        for (const auto& mode : refreshGuardCapModes) {
            auto requested = savedTarget;
            requested.adaptive = mode.adaptive;
            requested.adaptive_auto_base_fps_cap = mode.steady;
            requested.adaptive_fractional_real_frame_priority = mode.priority;
            requested.adaptive_stable_cadence = true;
            requested.adaptive_target_refresh_rate = true;
            requested.frame_generation_refresh_threshold = 60;
            requested.base_fps_cap = manualCap;
            const auto paused = resolveDisplayTarget(requested, requested, 60)
                .appliedProfile;
            expect(!effectiveFrameGenerationEnabled(paused, 60) &&
                    effectiveBaseFpsCap(paused, 40) == manualCap &&
                    effectiveBaseFpsCap(paused, 60) == manualCap,
                "The display guard must release Adaptive caps and retain only the manual cap");
            expect(effectiveBaseFpsCap(paused, staleCapRelease, 60) == manualCap &&
                    effectiveBaseFpsCap(paused, staleCapRelease, {}, 60) == manualCap &&
                    effectiveBaseFpsCap(paused, staleCapRelease, refreshGuardVrr, 60)
                        == manualCap,
                "Stale scheduler or VRR state must not override the paused manual cap");
            expect(!baseCapPacesOutputs(paused, manualCap, true, 60),
                "Refresh-paused generation must not reserve Fractional output deadlines");
            expect(!smoothCadenceBaseCapEligible(paused, true, false, 60) &&
                    !smoothCadencePacerHandoffGenerationLimit(
                        paused, true, false, 60, refreshGuardCadence, refreshGuardVrr),
                "The display guard must also release cadence-derived pacing owners");

            const auto resumed = resolveDisplayTarget(paused, requested, 90)
                .appliedProfile;
            const double resumedCap = mode.generatedCap.value_or(manualCap);
            expect(effectiveFrameGenerationEnabled(resumed, 90) &&
                    effectiveBaseFpsCap(resumed, 90) == resumedCap &&
                    effectiveBaseFpsCap(resumed, {}, refreshGuardVrr, 90) == resumedCap,
                "Generation and target-derived caps must resume with the applied display target");
            const auto missing = resolveDisplayTarget(paused, requested, std::nullopt)
                .appliedProfile;
            expect(effectiveFrameGenerationEnabled(missing, std::nullopt) &&
                    effectiveBaseFpsCap(missing, std::nullopt) == resumedCap &&
                    missing.target_fps == requested.target_fps,
                "Missing refresh feedback must restore normal caps and the fallback target");
            auto explicitlyOff = paused;
            explicitlyOff.frame_generation_enabled = false;
            expect(effectiveBaseFpsCap(explicitlyOff, 60) == 0.0,
                "Explicit Frame Generation Off must retain its existing all-caps-dormant policy");
            explicitlyOff.frame_generation_enabled = true;
            explicitlyOff.frame_generation_provisioned = false;
            expect(effectiveBaseFpsCap(explicitlyOff, 60) == 0.0,
                "An unprovisioned process must not acquire a manual cap through the display guard");
            expect(requested.base_fps_cap == manualCap &&
                    paused.base_fps_cap == manualCap &&
                    paused.frame_generation_enabled &&
                    paused.adaptive_auto_base_fps_cap == mode.steady &&
                    paused.adaptive_fractional_real_frame_priority == mode.priority,
                "Display pausing must preserve saved cap choices and live generation intent");
        }
    }

    auto steadyRefreshGuard = savedTarget;
    steadyRefreshGuard.adaptive_auto_base_fps_cap = true;
    steadyRefreshGuard.adaptive_target_refresh_rate = true;
    steadyRefreshGuard.frame_generation_refresh_threshold = 60;
    const auto pausedSteady = resolveDisplayTarget(
        steadyRefreshGuard, steadyRefreshGuard, 60).appliedProfile;
    RealFramePacer refreshGuardPacer;
    const auto capNow = RealFramePacer::TimePoint{} + std::chrono::seconds(1);
    static_cast<void>(refreshGuardPacer.schedule(capNow, 30.0));
    expect(refreshGuardPacer.schedule(capNow + std::chrono::milliseconds(1), 30.0)
                > capNow + std::chrono::milliseconds(1),
        "The regression fixture must begin with a pending half-target cap deadline");
    const auto pauseNow = capNow + std::chrono::milliseconds(2);
    expect(refreshGuardPacer.schedule(pauseNow,
                effectiveBaseFpsCap(pausedSteady, {}, {}, 60)) == pauseNow,
        "Refresh pausing must discard a previously scheduled automatic cap delay");
    auto withoutRefreshGuard = steadyRefreshGuard;
    withoutRefreshGuard.frame_generation_refresh_threshold = 0;
    const auto guardDisabled = resolveDisplayTarget(
        pausedSteady, withoutRefreshGuard, 60);
    expect(guardDisabled.decision.action == ProfileUpdateAction::ApplyLive &&
            guardDisabled.decision.baseFpsCapChanged &&
            effectiveBaseFpsCap(guardDisabled.appliedProfile, 60) == 30.0,
        "Disabling the refresh guard must restore the automatic cap and reset pacing live");
    const auto guardEnabled = resolveDisplayTarget(
        guardDisabled.appliedProfile, steadyRefreshGuard, 60);
    expect(guardEnabled.decision.action == ProfileUpdateAction::ApplyLive &&
            guardEnabled.decision.baseFpsCapChanged &&
            effectiveBaseFpsCap(guardEnabled.appliedProfile, 60) == 0.0,
        "Enabling the refresh guard must release the automatic cap and reset pacing live");
    auto manualTargetGuard = steadyRefreshGuard;
    manualTargetGuard.adaptive_target_refresh_rate = false;
    const auto pausedManualTarget = resolveDisplayTarget(
        manualTargetGuard, manualTargetGuard, 60).appliedProfile;
    expect(pausedManualTarget.target_fps == 90 &&
            effectiveBaseFpsCap(pausedManualTarget, 60) == 0.0 &&
            effectiveBaseFpsCap(pausedManualTarget, 61) == 45.0,
        "Refresh-cap release must also work with a manually selected Adaptive target");
    auto editedManual = steadyRefreshGuard;
    editedManual.base_fps_cap = 40;
    const auto pausedManualEdit = resolveDisplayTarget(pausedSteady, editedManual, 60);
    expect(pausedManualEdit.decision.action == ProfileUpdateAction::ApplyLive &&
            pausedManualEdit.decision.baseFpsCapChanged &&
            effectiveBaseFpsCap(pausedManualEdit.appliedProfile, 60) == 40.0,
        "Manual cap edits must reset pacing while the refresh guard owns the pause");

    const auto adaptiveSchedulerPolicy = generationSchedulerPolicy(current, 60);
    expect(adaptiveSchedulerPolicy &&
            adaptiveSchedulerPolicy->targetFps == current.target_fps &&
            adaptiveSchedulerPolicy->maximumMultiplier ==
                current.adaptive_max_multiplier &&
            adaptiveSchedulerPolicy->nearTargetNativePreference,
        "Adaptive must retain its configured target when refresh is available");

    auto fractionalSmooth = current;
    fractionalSmooth.adaptive_auto_base_fps_cap = false;
    fractionalSmooth.adaptive_stable_cadence = true;
    const auto fractionalSmoothPolicy = generationSchedulerPolicy(fractionalSmooth, 60);
    expect(fractionalSmoothPolicy && fractionalSmoothPolicy->stableCadence,
        "Fractional Adaptive must pass Smooth Cadence into its scheduler");

    auto steadyPacing = current;
    steadyPacing.target_fps = 120;
    steadyPacing.adaptive_auto_base_fps_cap = true;
    steadyPacing.adaptive_stable_cadence = true;
    AdaptiveSchedulerSnapshot acceptedTwoX{
        .phase = AdaptiveSchedulerPhase::StableCadence,
        .generationLimit = 1,
        .validatedGenerationLimit = 1,
        .stableCadenceLimit = 1,
        .stableCadenceEvaluationActive = false,
        .smoothedBaseFps = 60.0,
    };
    expect(smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedTwoX) == 1,
        "accepted target-matched Steady 2x did not hand pacing to ordered FIFO");
    const GamescopePresentationFeedback activeVrr{
        .vrrEnabled = true,
        .vrrCapable = true,
        .vrrActive = true,
    };
    expect(!smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 90, acceptedTwoX),
        "target-mismatched refresh incorrectly bypassed the Steady base cap");
    acceptedTwoX.stableCadenceEvaluationActive = true;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedTwoX),
        "unproven Smooth Cadence evaluation bypassed the Steady base cap");
    acceptedTwoX.stableCadenceEvaluationActive = false;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, true, 120, acceptedTwoX),
        "ordered-acquire recovery did not restore the Steady base cap");
    expect(!smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, false, false, 120, acceptedTwoX),
        "non-ordered transport received an ordered-FIFO pacing handoff");
    acceptedTwoX.smoothedBaseFps = 62.0;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedTwoX),
        "Steady pacing handoff remained active outside its target window");
    expect(smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedTwoX,
            activeVrr, 1) == 1,
        "active VRR FIFO handoff restored its cap from short return jitter");
    expect(!smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedTwoX,
            activeVrr, std::nullopt),
        "VRR FIFO handoff entered outside its qualified cadence window");
    const GamescopePresentationFeedback fixedRefresh{};
    expect(smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedTwoX,
            fixedRefresh, 1) == 1,
        "fixed-refresh handoff ignored its retained scheduler qualification");
    {
        using namespace std::chrono_literals;
        // Replay both initial turnover and later estimator jitter. Entry
        // remains strict; accepted cadence belongs to the scheduler's
        // sustained exit policy, not a second instantaneous threshold.
        SmoothCadencePacerHandoff handoff;
        const auto start = SmoothCadencePacerHandoff::TimePoint{10s};
        auto snapshot = acceptedTwoX;
        const auto step = [&](auto elapsed, double fps, bool pressure = false) {
            snapshot.smoothedBaseFps = fps;
            const auto now = start + elapsed;
            return handoff.update(now, smoothCadencePacerHandoffGenerationLimit(
                steadyPacing, true, pressure, 120, snapshot, fixedRefresh,
                handoff.activeGenerationLimit()));
        };
        expect(!step(0ms, 68.5929).active,
            "handoff retention admitted an unqualified initial cadence");
        expect(step(1ms, 60).active && step(17ms, 68.5929).active &&
                step(100ms, 62.36).active && step(251ms, 60).active &&
                step(1001ms, 60).active,
            "handoff queue turnover caused a spurious minute-long cooldown");
        expect(step(1100ms, 58.3101).active && step(2100ms, 60).active,
            "post-settling jitter invented a failed FIFO lifetime");
        snapshot.phase = AdaptiveSchedulerPhase::Active;
        snapshot.stableCadenceLimit.reset();
        expect(!step(2200ms, 54).active,
            "lost scheduler qualification did not release fixed-refresh FIFO");
        snapshot.phase = AdaptiveSchedulerPhase::StableCadence;
        snapshot.stableCadenceLimit = 1;
        expect(!step(2300ms, 60).active,
            "a genuine failed handoff bypassed its retry delay");
        handoff.reset();
        expect(step(0ms, 60).active && !step(10ms, 60, true).active,
            "cadence retention delayed the acquire-recovery safety exit");
        handoff.reset();
        expect(step(0ms, 60).active, "handoff did not restart after reset");
        snapshot.stableCadenceEvaluationActive = true;
        expect(!step(10ms, 60).active,
            "cadence retention bypassed an active scheduler probe");
    }
    acceptedTwoX.smoothedBaseFps = 60.0;
    auto fractionalVrr = steadyPacing;
    fractionalVrr.adaptive_auto_base_fps_cap = false;
    expect(smoothCadencePacerHandoffGenerationLimit(
            fractionalVrr, true, false, 120, acceptedTwoX,
            activeVrr) == 1,
        "accepted uncapped Fractional 2x did not hand pacing to VRR FIFO");
    expect(!smoothCadencePacerHandoffGenerationLimit(
            fractionalVrr, true, false, 120, acceptedTwoX,
            fixedRefresh),
        "Fractional integer FIFO handoff changed fixed-refresh pacing");
    auto unacceptedFractional = acceptedTwoX;
    unacceptedFractional.stableCadenceLimit.reset();
    unacceptedFractional.phase = AdaptiveSchedulerPhase::Active;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            fractionalVrr, true, false, 120, unacceptedFractional,
            activeVrr),
        "variable Fractional planning entered the integer FIFO handoff");
    {
        // Fractional's held-source native probe pauses an accepted VRR
        // handoff for a few native frames. A rejected probe returns to the
        // accepted 2x, whose handoff must resume without a FIFO cooldown.
        using namespace std::chrono_literals;
        SmoothCadencePacerHandoff handoff;
        const auto start = SmoothCadencePacerHandoff::TimePoint{10s};
        auto snapshot = acceptedTwoX;
        const auto step = [&](auto elapsed) {
            const auto eligible = smoothCadencePacerHandoffGenerationLimit(
                fractionalVrr, true, false, 120, snapshot, activeVrr,
                handoff.activeGenerationLimit());
            return handoff.update(start + elapsed, eligible,
                !eligible && fractionalNativeProbeHandoffPause(
                    fractionalVrr, snapshot, handoff.activeGenerationLimit()),
                120);
        };
        expect(step(0ms).active,
            "accepted Fractional 2x did not enter its VRR FIFO handoff");
        snapshot.phase = AdaptiveSchedulerPhase::NativeCadenceProbe;
        snapshot.nativeCadenceProbeActive = true;
        expect(!step(17ms).active,
            "a held-source native probe kept the FIFO handoff");
        snapshot.phase = AdaptiveSchedulerPhase::StableCadence;
        snapshot.nativeCadenceProbeActive = false;
        expect(step(84ms).active,
            "a rejected held-source native probe armed a FIFO failure cooldown");
        snapshot.phase = AdaptiveSchedulerPhase::Active;
        snapshot.stableCadenceLimit.reset();
        expect(!step(100ms).active,
            "lost Fractional qualification did not release VRR FIFO");
        snapshot.phase = AdaptiveSchedulerPhase::StableCadence;
        snapshot.stableCadenceLimit = 1;
        expect(!step(117ms).active,
            "a genuine failed Fractional handoff bypassed its retry delay");
    }
    {
        auto probing = acceptedTwoX;
        probing.phase = AdaptiveSchedulerPhase::NativeCadenceProbe;
        probing.nativeCadenceProbeActive = true;
        expect(fractionalNativeProbeHandoffPause(fractionalVrr, probing, 1),
            "Fractional's native probe did not pause its accepted handoff");
        auto recoveryFractional = fractionalVrr;
        recoveryFractional.dynamic_cadence_recovery = true;
        expect(!fractionalNativeProbeHandoffPause(recoveryFractional, probing, 1),
            "a Dynamic Cadence Recovery profile entered the held-probe pause");
        expect(!fractionalNativeProbeHandoffPause(steadyPacing, probing, 1),
            "Steady entered the Fractional held-probe pause");
        expect(!fractionalNativeProbeHandoffPause(fractionalVrr, probing,
                std::nullopt),
            "a held-probe pause was reported without an active handoff");
        probing.nativeCadenceProbeActive = false;
        expect(!fractionalNativeProbeHandoffPause(fractionalVrr, probing, 1),
            "ordinary qualification loss became a planned held-probe pause");
    }
    fractionalVrr.base_fps_cap = 60;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            fractionalVrr, true, false, 120, acceptedTwoX,
            activeVrr),
        "manual Fractional cap was bypassed by FIFO");
    fractionalVrr.base_fps_cap = 0;
    fractionalVrr.adaptive_fractional_real_frame_priority =
        ls::AdaptiveFractionalRealFramePriority::Low;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            fractionalVrr, true, false, 120, acceptedTwoX,
            activeVrr),
        "Fractional Real Frame Priority was bypassed by FIFO");
    fractionalVrr.adaptive_fractional_real_frame_priority =
        ls::AdaptiveFractionalRealFramePriority::Auto;
    fractionalVrr.dynamic_cadence_recovery = true;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            fractionalVrr, true, false, 120, acceptedTwoX,
            activeVrr),
        "Dynamic Cadence Recovery entered the Fractional FIFO handoff");
    fractionalVrr.dynamic_cadence_recovery = false;
    acceptedTwoX.stableCadenceEvaluationActive = true;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            fractionalVrr, true, false, 120, acceptedTwoX,
            activeVrr),
        "unaccepted Fractional cadence entered VRR FIFO");
    acceptedTwoX.stableCadenceEvaluationActive = false;
    acceptedTwoX.targetOutputClockActive = true;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            fractionalVrr, true, false, 120, acceptedTwoX,
            activeVrr),
        "Fractional target clock was bypassed before constant-cadence planning");
    acceptedTwoX.targetOutputClockActive = false;
    acceptedTwoX.efficiencyProbeGenerationLimit = 0;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            fractionalVrr, true, false, 120, acceptedTwoX,
            activeVrr),
        "Fractional efficiency probe entered VRR FIFO");
    acceptedTwoX.efficiencyProbeGenerationLimit.reset();
    steadyPacing.adaptive_auto_base_fps_cap = false;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedTwoX),
        "Fractional Adaptive incorrectly bypassed a nonexistent Steady cap");
    steadyPacing.adaptive_auto_base_fps_cap = true;
    expect(smoothCadenceBaseCapEligible(
            steadyPacing, true, false, 120),
        "target-matched ordered Steady mode did not enable integer-cap qualification");
    expect(!smoothCadenceBaseCapEligible(
            steadyPacing, true, false, 120, activeVrr),
        "Steady Adaptive enabled its fixed-refresh cap ladder under VRR");
    expect(!smoothCadenceBaseCapEligible(
            steadyPacing, false, false, 120),
        "non-ordered transport enabled the Steady integer-cap ladder");
    expect(!smoothCadenceBaseCapEligible(
            steadyPacing, true, true, 120),
        "ordered-acquire recovery did not suspend the integer-cap ladder");
    expect(!smoothCadenceBaseCapEligible(
            steadyPacing, true, false, 90),
        "target-mismatched refresh enabled the Steady integer-cap ladder");
    steadyPacing.adaptive_stable_cadence = false;
    expect(!smoothCadenceBaseCapEligible(
            steadyPacing, true, false, 120),
        "Fractional policy enabled the Steady integer-cap ladder");
    steadyPacing.adaptive_stable_cadence = true;

    auto fixedPacing = current;
    fixedPacing.adaptive = false;
    fixedPacing.multiplier = 3;
    fixedPacing.adaptive_stable_cadence = true;
    fixedPacing.base_fps_cap = 0;
    fixedPacing.dynamic_cadence_recovery = false;
    expect(fixedSmoothCadenceFifoEligible(
            fixedPacing, true, false, 120),
        "ordered Fixed Smooth Cadence did not select FIFO pacing");
    for (size_t multiplier = 2; multiplier <= 5; ++multiplier) {
        fixedPacing.multiplier = multiplier;
        expect(fixedSmoothCadenceFifoEligible(
                fixedPacing, true, false, 120),
            "ordered FIFO did not retain the full Fixed multiplier");
    }
    fixedPacing.multiplier = 3;
    const GamescopePresentationFeedback vrrDisabled{
        .vrrEnabled = false,
        .vrrCapable = true,
        .vrrActive = false,
        .allowTearing = true,
    };
    expect(!gamescopePresentationPacingOwnerChanged(
            fixedPacing, true, false, 120, acceptedTwoX, std::nullopt,
            vrrDisabled, activeVrr),
        "Fixed Smooth Cadence changed FIFO pacing owner under VRR");
    auto ordinaryFixed = fixedPacing;
    ordinaryFixed.adaptive_stable_cadence = false;
    expect(!gamescopePresentationPacingOwnerChanged(
            ordinaryFixed, true, false, 120, acceptedTwoX, std::nullopt,
            vrrDisabled, activeVrr),
        "ordinary Fixed treated VRR feedback as a pacing-owner reset");
    auto fractionalAdaptive = steadyPacing;
    fractionalAdaptive.adaptive_stable_cadence = false;
    expect(!gamescopePresentationPacingOwnerChanged(
            fractionalAdaptive, true, false, 120, acceptedTwoX, std::nullopt,
            vrrDisabled, activeVrr),
        "Fractional Adaptive treated VRR feedback as a pacing-owner reset");
    expect(!gamescopePresentationPacingOwnerChanged(
            steadyPacing, true, false, 120, acceptedTwoX, 1,
            vrrDisabled, activeVrr),
        "validated Steady 2x reset its FIFO pacing owner under VRR");
    for (const bool smooth : {false, true}) {
        auto retryProfile = steadyPacing;
        retryProfile.adaptive_stable_cadence = smooth;
        for (const bool enable : {false, true}) {
            const auto& before = enable ? vrrDisabled : activeVrr;
            const auto& after = enable ? activeVrr : vrrDisabled;
            expect(gamescopeHigherLoadRetryChanged(
                    retryProfile, true, false, 120, before, after),
                "confirmed VRR preference change did not refresh Adaptive retries");
            expect(!gamescopeHigherLoadRetryChanged(
                    retryProfile, false, false, 120, before, after),
                "non-ordered presentation refreshed Adaptive retries");
            expect(!gamescopeHigherLoadRetryChanged(
                    retryProfile, true, true, 120, before, after),
                "transport recovery discarded rejected-workload history");
            expect(!gamescopeHigherLoadRetryChanged(
                    fixedPacing, true, false, 120, before, after),
                "Fixed mode responded to Adaptive retry policy");
        }
        auto overlay = activeVrr;
        overlay.vrrActive = false;
        expect(!gamescopeHigherLoadRetryChanged(
                retryProfile, true, false, 120, activeVrr, overlay),
            "overlay activity discarded rejected-workload history");
        overlay = activeVrr;
        overlay.allowTearing = !overlay.allowTearing.value_or(false);
        expect(!gamescopeHigherLoadRetryChanged(
                retryProfile, true, false, 120, activeVrr, overlay),
            "tearing feedback discarded rejected-workload history");
        expect(!gamescopeHigherLoadRetryChanged(
                retryProfile, true, false, 120, {}, activeVrr),
            "initial feedback was mistaken for a policy change");
        expect(!gamescopeHigherLoadRetryChanged(
                retryProfile, true, false, 120, activeVrr, {}),
            "missing feedback discarded rejected-workload history");
        auto incapable = activeVrr;
        incapable.vrrCapable = false;
        expect(!gamescopeHigherLoadRetryChanged(
                retryProfile, true, false, 120, vrrDisabled, incapable),
            "incapable VRR request discarded rejected-workload history");
    }

    auto acceptedThreeX = acceptedTwoX;
    acceptedThreeX.generationLimit = 2;
    acceptedThreeX.validatedGenerationLimit = 2;
    acceptedThreeX.stableCadenceLimit = 2;
    acceptedThreeX.smoothedBaseFps = 40.0;
    expect(smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedThreeX,
            activeVrr) == 2,
        "validated Steady 3x did not hand pacing to ordered FIFO under VRR");
    expect(smoothCadencePacerHandoffGenerationLimit(
            fractionalVrr, true, false, 120, acceptedThreeX,
            activeVrr) == 2,
        "accepted uncapped Fractional 3x did not hand pacing to VRR FIFO");
    expect(!smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedThreeX,
            fixedRefresh),
        "Steady 3x FIFO handoff changed fixed-refresh pacing");
    acceptedThreeX.stableCadenceLimit.reset();
    acceptedThreeX.phase = AdaptiveSchedulerPhase::Active;
    acceptedThreeX.smoothedBaseFps = 50.0;
    expect(smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedThreeX,
            activeVrr) == 2,
        "validated variable 3x did not qualify for the VRR FIFO test");
    expect(!smoothCadencePacerHandoffGenerationLimit(
            fractionalVrr, true, false, 120, acceptedThreeX,
            activeVrr),
        "variable Fractional 3x request was forced into a full FIFO batch");
    acceptedThreeX.smoothedBaseFps = 55.0;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedThreeX,
            activeVrr),
        "VRR full 3x exceeded the bounded real-FPS tradeoff");
    acceptedThreeX.smoothedBaseFps = 50.0;
    acceptedThreeX.rampEvaluationActive = true;
    acceptedThreeX.phase = AdaptiveSchedulerPhase::RampEvaluation;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedThreeX,
            activeVrr),
        "unvalidated ramp used VRR full-rung FIFO");
    acceptedThreeX.rampEvaluationActive = false;
    acceptedThreeX.phase = AdaptiveSchedulerPhase::Active;
    acceptedThreeX.efficiencyProbeGenerationLimit = 1;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedThreeX,
            activeVrr),
        "lower-load efficiency probe used VRR full-rung FIFO");
    expect(smoothCadencePacerHandoffPlannedProbe(
            steadyPacing, true, false, 120, acceptedThreeX,
            activeVrr, 2),
        "planned lower-load Steady VRR probe did not preserve 3x retry eligibility");
    expect(!smoothCadencePacerHandoffPlannedProbe(
            steadyPacing, true, false, 120, acceptedThreeX,
            fixedRefresh, 2),
        "fixed-refresh efficiency probe bypassed its existing retry behavior");
    expect(!smoothCadencePacerHandoffPlannedProbe(
            fractionalVrr, true, false, 120, acceptedThreeX,
            activeVrr, 2),
        "Fractional efficiency probe entered the Steady-only retry exception");
    acceptedThreeX.pacedLoadValidationPending = true;
    expect(smoothCadencePacerHandoffPlannedProbe(
            fractionalVrr, true, false, 120, acceptedThreeX, activeVrr, 2),
        "fresh Fractional pacing comparison armed an unrelated FIFO cooldown");
    auto manuallyCappedFractional = fractionalVrr;
    manuallyCappedFractional.base_fps_cap = 60;
    expect(!smoothCadencePacerHandoffPlannedProbe(
            manuallyCappedFractional, true, false, 120, acceptedThreeX, activeVrr, 2),
        "manual Fractional cap entered the fresh pacing probe exception");
    acceptedThreeX.pacedLoadValidationPending = false;
    expect(!smoothCadencePacerHandoffPlannedProbe(
            steadyPacing, false, false, 120, acceptedThreeX,
            activeVrr, 2),
        "lost ordered transport bypassed the handoff retry guard");
    expect(!smoothCadencePacerHandoffPlannedProbe(
            steadyPacing, true, true, 120, acceptedThreeX,
            activeVrr, 2),
        "ordered-acquire recovery bypassed the handoff retry guard");
    expect(!smoothCadencePacerHandoffPlannedProbe(
            steadyPacing, true, false, 120, acceptedThreeX,
            activeVrr, 1),
        "2x handoff entered the higher-rung probe exception");
    acceptedThreeX.rampEvaluationActive = true;
    expect(!smoothCadencePacerHandoffPlannedProbe(
            steadyPacing, true, false, 120, acceptedThreeX,
            activeVrr, 2),
        "ramp evaluation bypassed the handoff retry guard");
    acceptedThreeX.rampEvaluationActive = false;
    acceptedThreeX.rearmRequired = true;
    expect(!smoothCadencePacerHandoffPlannedProbe(
            steadyPacing, true, false, 120, acceptedThreeX,
            activeVrr, 2),
        "scheduler rearm bypassed the handoff retry guard");
    acceptedThreeX.rearmRequired = false;
    acceptedThreeX.efficiencyProbeGenerationLimit.reset();
    acceptedThreeX.generationLimit = 1;
    acceptedThreeX.validatedGenerationLimit = 1;
    acceptedThreeX.pacedLoadRollbackGenerationLimit = 2;
    expect(smoothCadencePacerHandoffPlannedProbe(
            steadyPacing, true, false, 120, acceptedThreeX, activeVrr, 2),
        "measured pacing rollback armed a separate FIFO failure cooldown");
    expect(smoothCadencePacerHandoffPlannedProbe(
            fractionalVrr, true, false, 120, acceptedThreeX, activeVrr, 2),
        "accepted Fractional pacing rollback armed a FIFO failure cooldown");
    expect(!smoothCadencePacerHandoffPlannedProbe(
            steadyPacing, true, true, 120, acceptedThreeX, activeVrr, 2),
        "paced rollback bypassed actual acquire recovery");
    expect(!smoothCadencePacerHandoffPlannedProbe(
            steadyPacing, true, false, 120, acceptedThreeX, activeVrr, 3),
        "paced rollback bypassed another rung's FIFO failure cooldown");
    acceptedThreeX.pacedLoadRollbackGenerationLimit.reset();
    expect(!smoothCadencePacerHandoffPlannedProbe(
            steadyPacing, true, false, 120, acceptedThreeX, activeVrr, 2),
        "ordinary qualification loss became a planned pacing rollback");
    acceptedThreeX.generationLimit = 2;
    acceptedThreeX.validatedGenerationLimit = 2;
    acceptedThreeX.stableCadenceLimit = 2;
    acceptedThreeX.stableCadenceEvaluationActive = true;
    acceptedThreeX.phase = AdaptiveSchedulerPhase::StableCadence;
    expect(!smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedThreeX,
            activeVrr),
        "unproven 3x Smooth Cadence entered VRR FIFO");
    expect(smoothCadencePacerHandoffGenerationLimit(
            steadyPacing, true, false, 120, acceptedThreeX,
            activeVrr, 2) == 2,
        "active 3x FIFO handoff did not survive its same-rung evaluation");
    acceptedThreeX.stableCadenceEvaluationActive = false;
    steadyPacing.adaptive_max_multiplier = 5;
    fractionalVrr.adaptive_max_multiplier = 5;
    for (size_t generationLimit = 2; generationLimit <= 4;
            ++generationLimit) {
        acceptedThreeX.generationLimit = generationLimit;
        acceptedThreeX.validatedGenerationLimit = generationLimit;
        acceptedThreeX.stableCadenceLimit = generationLimit;
        acceptedThreeX.smoothedBaseFps =
            120.0 / static_cast<double>(generationLimit + 1);
        expect(smoothCadencePacerHandoffGenerationLimit(
                steadyPacing, true, false, 120, acceptedThreeX,
                activeVrr) == generationLimit,
            "validated higher Steady rung did not select VRR FIFO");
        expect(smoothCadencePacerHandoffGenerationLimit(
                fractionalVrr, true, false, 120, acceptedThreeX,
                activeVrr) == generationLimit,
            "accepted higher Fractional rung did not select VRR FIFO");
    }
    steadyPacing.adaptive_max_multiplier = 3;
    acceptedThreeX.generationLimit = 2;
    acceptedThreeX.validatedGenerationLimit = 2;
    acceptedThreeX.stableCadenceLimit = 2;
    acceptedThreeX.smoothedBaseFps = 40.0;
    expect(!gamescopePresentationPacingOwnerChanged(
            steadyPacing, true, false, 120, acceptedThreeX, std::nullopt,
            vrrDisabled, activeVrr),
        "validated Steady 3x scheduled an unnecessary reset before VRR FIFO");
    fixedPacing.adaptive_stable_cadence = false;
    expect(!fixedSmoothCadenceFifoEligible(
            fixedPacing, true, false, 120),
        "Fixed without Smooth Cadence selected FIFO full-cadence pacing");
    fixedPacing.adaptive_stable_cadence = true;
    expect(!fixedSmoothCadenceFifoEligible(
            fixedPacing, true, false, std::nullopt),
        "Fixed selected full-cadence pacing without refresh feedback");
    expect(!fixedSmoothCadenceFifoEligible(
            fixedPacing, false, false, 120),
        "non-ordered transport enabled Fixed Smooth Cadence");
    expect(!fixedSmoothCadenceFifoEligible(
            fixedPacing, true, true, 120),
        "ordered-acquire recovery did not suspend Fixed Smooth Cadence");
    fixedPacing.base_fps_cap = 40;
    expect(!fixedSmoothCadenceFifoEligible(
            fixedPacing, true, false, 120),
        "Fixed Smooth Cadence overrode an explicit real-frame cap");
    fixedPacing.base_fps_cap = 0;
    fixedPacing.dynamic_cadence_recovery = true;
    expect(!fixedSmoothCadenceFifoEligible(
            fixedPacing, true, false, 120),
        "Fixed Smooth Cadence interfered with Dynamic Cadence Recovery");

    auto next = current;
    next.target_fps = 120;
    decision = classifyProfileUpdate(current, next, 3, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive,
        "Adaptive target changes must apply without rebuilding GPU resources");
    expect(decision.generationPolicyChanged &&
            profileUpdateInvalidatesTransientGenerationRecovery(decision),
        "Adaptive target changes must reset scheduler policy and old recovery");

    next = current;
    next.adaptive_stable_cadence = true;
    decision = classifyProfileUpdate(current, next, 3, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            profileUpdateInvalidatesTransientGenerationRecovery(decision),
        "Smooth Cadence must start a fresh recovery episode");

    next = current;
    next.dynamic_cadence_recovery = true;
    decision = classifyProfileUpdate(current, next, 3, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.generationPolicyChanged &&
            profileUpdateInvalidatesTransientGenerationRecovery(decision),
        "Adaptive Dynamic Cadence Recovery must start a fresh recovery episode");
    expect(dynamicCadenceRecoveryEnabled(next),
        "An uncapped Adaptive profile must allow dynamic cadence recovery");
    next.base_fps_cap = 30;
    expect(!dynamicCadenceRecoveryEnabled(next),
        "A base FPS cap must suppress native-cadence probes");
    next.base_fps_cap = 0;
    next.adaptive_auto_base_fps_cap = true;
    expect(!dynamicCadenceRecoveryEnabled(next),
        "Adaptive auto-cap must suppress native-cadence probes");
    next.adaptive_auto_base_fps_cap = false;
    next.adaptive = false;
    expect(dynamicCadenceRecoveryEnabled(next),
        "Fixed mode must allow global cadence recovery");
    const auto fixedRecoveryPolicy = generationSchedulerPolicy(next, 60);
    expect(fixedRecoveryPolicy &&
            fixedRecoveryPolicy->targetFps == 60 &&
            fixedRecoveryPolicy->maximumMultiplier == 2 &&
            !fixedRecoveryPolicy->stableCadence &&
            !fixedRecoveryPolicy->nearTargetNativePreference &&
            fixedRecoveryPolicy->dynamicCadenceRecovery,
        "Fixed recovery must follow refresh with its multiplier as a ceiling "
        "without enabling Adaptive-only native preference");
    expect(!generationSchedulerPolicy(next, std::nullopt),
        "Fixed recovery must not borrow Adaptive's hidden target");
    expect(generationSchedulerPolicy(next, 90)->targetFps == 90,
        "Fixed recovery must recalibrate when confirmed refresh changes");
    expect(generationSchedulerPolicy(next, 90)
                ->dynamicCadenceProbeIntervalSeconds == 2.0F,
        "Fixed recovery must retain its configured probe interval");
    expect(!generationSchedulerPolicy(next, 0),
        "Fixed recovery must reject an unsupported refresh target");
    next.multiplier = 5;
    const auto fixedFiveXRecoveryPolicy = generationSchedulerPolicy(next, 60);
    expect(fixedFiveXRecoveryPolicy &&
            fixedFiveXRecoveryPolicy->maximumMultiplier == 5,
        "Fixed recovery must support the 5x generated-frame capacity");
    next.multiplier = 6;
    expect(!generationSchedulerPolicy(next, 60),
        "Fixed recovery must fail closed beyond the supported 5x capacity");

    auto fixedWithoutRecovery = current;
    fixedWithoutRecovery.adaptive = false;
    auto fixedWithRecovery = fixedWithoutRecovery;
    fixedWithRecovery.dynamic_cadence_recovery = true;
    decision = classifyProfileUpdate(
        fixedWithoutRecovery, fixedWithRecovery, 3, true
    );
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.generationPolicyChanged &&
            profileUpdateInvalidatesTransientGenerationRecovery(decision),
        "Fixed Dynamic Cadence Recovery must start a fresh recovery episode");

    auto fasterRecovery = next;
    fasterRecovery.multiplier = 2;
    fasterRecovery.dynamic_cadence_probe_interval_seconds = 0.25F;
    next.multiplier = 2;
    decision = classifyProfileUpdate(next, fasterRecovery, 3, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.dynamicCadenceProbeIntervalChanged &&
            !decision.generationPolicyChanged,
        "Probe-interval changes must apply live without resetting policy");

    auto dormantRecoveryInterval = current;
    dormantRecoveryInterval.dynamic_cadence_probe_interval_seconds = 3;
    decision = classifyProfileUpdate(current, dormantRecoveryInterval, 3, true);
    expect(decision.action == ProfileUpdateAction::NoRuntimeChange &&
            !decision.dynamicCadenceProbeIntervalChanged,
        "A dormant probe interval must remain saved without disturbing runtime");

    next = current;
    next.adaptive_max_multiplier = 4;
    decision = classifyProfileUpdate(current, next, 3, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive,
        "Adaptive 4x must use the capacity already reserved by Adaptive");
    decision = classifyProfileUpdate(current, next, 2, true);
    expect(decision.action == ProfileUpdateAction::DeferUntilSwapchainRecreation &&
            decision.generatedFrameCapacityExceeded &&
            liveProfileResourceRecreationAvailable(decision, true),
        "Adaptive capacity growth must request recreation when images are unavailable");
    expect(!liveProfileResourceRecreationAvailable(decision, false),
        "Adaptive capacity growth must require retained frame-generation resources");

    next = current;
    next.adaptive_max_multiplier = 5;
    decision = classifyProfileUpdate(current, next, 4, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive,
        "Adaptive 5x must use four reserved generated-frame outputs");
    decision = classifyProfileUpdate(current, next, 3, true);
    expect(decision.action == ProfileUpdateAction::DeferUntilSwapchainRecreation &&
            decision.generatedFrameCapacityExceeded,
        "Adaptive 5x must recreate when its fourth generated output is unavailable");

    next = current;
    next.base_fps_cap = 60;
    decision = classifyProfileUpdate(current, next, 3, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive,
        "Base FPS cap changes must not rebuild GPU resources");
    expect(decision.baseFpsCapChanged,
        "Base FPS cap changes must reset presentation timing");

    for (const auto target : {90U, 120U, 144U}) {
        for (const bool smooth : {false, true}) {
            auto fractional = adaptiveProfile();
            fractional.target_fps = target;
            fractional.base_fps_cap = target / 2;
            fractional.adaptive_stable_cadence = smooth;
            auto steady = fractional;
            steady.adaptive_auto_base_fps_cap = true;
            expect(effectiveBaseFpsCap(fractional) == effectiveBaseFpsCap(steady),
                "Live cadence-style regression must keep the numeric cap unchanged");
            for (const bool toSteady : {true, false}) {
                const auto& before = toSteady ? fractional : steady;
                const auto& after = toSteady ? steady : fractional;
                const auto plan = planProfileUpdate(before, after, 3, true);
                expect(plan.decision.action == ProfileUpdateAction::ApplyLive &&
                        plan.decision.generationPolicyChanged &&
                        !plan.decision.baseFpsCapChanged &&
                        !plan.decision.swapchainRecreationDeferred &&
                        !plan.decision.processRestartDeferred &&
                        profileUpdateInvalidatesTransientGenerationRecovery(
                            plan.decision) &&
                        plan.appliedProfile.adaptive_auto_base_fps_cap == toSteady,
                    "Equal-cap Fractional/Steady switches must reset live scheduler policy and recovery");
                expect(planProfileUpdate(plan.appliedProfile, after, 3, true)
                        .decision.action == ProfileUpdateAction::NoRuntimeChange,
                    "An applied cadence-style switch must not repeatedly reset policy");
            }
            fractional.frame_generation_enabled = false;
            steady.frame_generation_enabled = false;
            for (const bool toSteady : {true, false}) {
                const auto& before = toSteady ? fractional : steady;
                const auto& after = toSteady ? steady : fractional;
                const auto dormant = planProfileUpdate(before, after, 3, true);
                expect(dormant.decision.action == ProfileUpdateAction::NoRuntimeChange &&
                        dormant.appliedProfile.adaptive_auto_base_fps_cap == toSteady,
                    "Disabled generation must save the cadence style without resetting policy");
            }
            fractional.frame_generation_enabled = true;
            steady.frame_generation_enabled = true;
            fractional.frame_generation_refresh_threshold = target;
            steady.frame_generation_refresh_threshold = target;
            expect(resolveDisplayTarget(fractional, steady, target)
                    .decision.action == ProfileUpdateAction::NoRuntimeChange,
                "Refresh-suspended generation must keep the cadence style dormant");
            fractional.frame_generation_refresh_threshold = 0;
            steady.frame_generation_refresh_threshold = 0;
            fractional.adaptive = false;
            steady.adaptive = false;
            expect(planProfileUpdate(fractional, steady, 3, true)
                    .decision.action == ProfileUpdateAction::NoRuntimeChange,
                "Fixed must keep the saved Adaptive cadence style dormant");
        }
    }

    next = current;
    next.adaptive_auto_base_fps_cap = true;
    decision = classifyProfileUpdate(current, next, 3, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive,
        "Adaptive auto-cap changes must apply without rebuilding resources");
    expect(decision.baseFpsCapChanged &&
            profileUpdateInvalidatesTransientGenerationRecovery(decision),
        "Adaptive Steady mode must reset presentation timing and old recovery");
    expect(effectiveBaseFpsCap(next) == 45.0,
        "Adaptive auto-cap did not derive half of the 90 FPS target");
    const AdaptiveSchedulerSnapshot collapsedAutomaticCap{
        .automaticBaseCapSuppressed = true,
    };
    expect(effectiveBaseFpsCap(next, collapsedAutomaticCap) == 0.0,
        "A proven Ordered-SDR collapse did not release the automatic cap");
    expect(effectiveBaseFpsCap(
            next, collapsedAutomaticCap, activeVrr) == 45.0,
        "VRR did not restore the target clock after an Ordered-SDR cap release");

    auto overlappingCaps = next;
    overlappingCaps.base_fps_cap = 30;
    expect(effectiveBaseFpsCap(overlappingCaps) == 45.0,
        "Adaptive auto-cap must take priority over the saved manual cap");

    auto resumedManualCap = overlappingCaps;
    resumedManualCap.adaptive_auto_base_fps_cap = false;
    expect(effectiveBaseFpsCap(resumedManualCap) == 30.0,
        "Disabling Adaptive auto-cap must restore the saved manual cap");
    expect(effectiveBaseFpsCap(
                resumedManualCap, collapsedAutomaticCap) == 30.0,
        "Scheduler headroom incorrectly released an explicit manual cap");
    decision = classifyProfileUpdate(
        overlappingCaps, resumedManualCap, 3, true
    );
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.baseFpsCapChanged,
        "Restoring the manual cap must reset presentation timing live");

    auto fractionalPriority = resumedManualCap;
    fractionalPriority.target_fps = 120;
    fractionalPriority.adaptive_fractional_real_frame_priority =
        ls::AdaptiveFractionalRealFramePriority::Low;
    expect(effectiveBaseFpsCap(fractionalPriority) == 72.0,
        "Low Fractional priority did not select the stable 3:2 ratio");
    fractionalPriority.adaptive_fractional_real_frame_priority =
        ls::AdaptiveFractionalRealFramePriority::Medium;
    expect(effectiveBaseFpsCap(fractionalPriority) == 80.0,
        "Medium Fractional priority did not select the stable 2:1 ratio");
    fractionalPriority.adaptive_fractional_real_frame_priority =
        ls::AdaptiveFractionalRealFramePriority::High;
    expect(effectiveBaseFpsCap(fractionalPriority) == 90.0,
        "High Fractional priority did not select the stable 3:1 ratio");
    fractionalPriority.adaptive_fractional_real_frame_priority =
        ls::AdaptiveFractionalRealFramePriority::VeryHigh;
    expect(effectiveBaseFpsCap(fractionalPriority) == 96.0,
        "Very High Fractional priority did not select the stable 4:1 ratio");
    expect(fractionalRealFramePriorityActive(fractionalPriority),
        "An explicit Fractional priority was not recognized as cap owner");
    decision = classifyProfileUpdate(
        resumedManualCap, fractionalPriority, 3, true
    );
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.baseFpsCapChanged,
        "Fractional priority changes must reset presentation timing live");

    fractionalPriority.adaptive_fractional_real_frame_priority =
        ls::AdaptiveFractionalRealFramePriority::Auto;
    expect(!fractionalRealFramePriorityActive(fractionalPriority) &&
            effectiveBaseFpsCap(fractionalPriority) == 30.0,
        "Automatic Fractional priority changed today's manual-cap behavior");
    fractionalPriority.adaptive = false;
    fractionalPriority.adaptive_fractional_real_frame_priority =
        ls::AdaptiveFractionalRealFramePriority::VeryHigh;
    expect(!fractionalRealFramePriorityActive(fractionalPriority) &&
            effectiveBaseFpsCap(fractionalPriority) == 30.0,
        "Dormant Fractional priority overrode Fixed mode's manual cap");
    auto fixedPriorityChange = fractionalPriority;
    fixedPriorityChange.adaptive_fractional_real_frame_priority =
        ls::AdaptiveFractionalRealFramePriority::Low;
    decision = classifyProfileUpdate(
        fractionalPriority, fixedPriorityChange, 3, true
    );
    expect(decision.action == ProfileUpdateAction::NoRuntimeChange,
        "Dormant Fractional priority triggered a Fixed runtime transition");

    auto oddTarget = next;
    oddTarget.target_fps = 165;
    expect(effectiveBaseFpsCap(oddTarget) == 82.5,
        "Adaptive auto-cap lost a fractional half-target cadence");

    auto fixedAutoCap = next;
    fixedAutoCap.adaptive = false;
    fixedAutoCap.base_fps_cap = 30;
    expect(effectiveBaseFpsCap(fixedAutoCap) == 30.0,
        "Adaptive auto-cap incorrectly overrode Fixed mode's manual cap");
    expect(effectiveBaseFpsCap(
                fixedAutoCap, collapsedAutomaticCap) == 30.0,
        "Adaptive scheduler headroom incorrectly changed Fixed pacing");

    next = current;
    next.frame_generation_provisioned = false;
    const auto provisioningPlan = planProfileUpdate(current, next, 3, true);
    expect(provisioningPlan.decision.action ==
                ProfileUpdateAction::DeferUntilProcessRestart &&
            provisioningPlan.decision.processRestartDeferred &&
            provisioningPlan.appliedProfile.frame_generation_provisioned &&
            provisioningPlan.appliedProfile.frame_generation_enabled,
        "Frame Generation provisioning must remain applied until restart");

    next = current;
    next.frame_generation_enabled = false;
    decision = classifyProfileUpdate(current, next, 3, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive,
        "Turning generation off must not tear down the context");

    auto disabled = current;
    disabled.frame_generation_enabled = false;
    disabled.base_fps_cap = 30;
    expect(effectiveBaseFpsCap(disabled) == 0.0,
        "Frame Generation Off must make the saved Real FPS Limit dormant");
    auto enabledWithSavedCap = disabled;
    enabledWithSavedCap.frame_generation_enabled = true;
    decision = classifyProfileUpdate(disabled, enabledWithSavedCap, 3, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.baseFpsCapChanged &&
            effectiveBaseFpsCap(enabledWithSavedCap) == 30.0,
        "Turning generation back on must restore and reset the saved cap");
    decision = classifyProfileUpdate(disabled, current, 3, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive,
        "Turning generation back on must reuse retained resources");
    decision = classifyProfileUpdate(disabled, current, 0, false);
    expect(decision.action == ProfileUpdateAction::DeferUntilProcessRestart &&
            decision.processRestartDeferred &&
            !liveProfileResourceRecreationAvailable(decision, false),
        "Turning generation on without resources must wait for process restart");
    auto unavailableEnableWithCap = current;
    unavailableEnableWithCap.base_fps_cap = 48;
    auto unavailableEnablePlan = planProfileUpdate(
        disabled, unavailableEnableWithCap, 0, false
    );
    expect(unavailableEnablePlan.decision.action ==
                ProfileUpdateAction::DeferUntilProcessRestart &&
            unavailableEnablePlan.decision.processRestartDeferred &&
            !unavailableEnablePlan.decision.baseFpsCapChanged &&
            !unavailableEnablePlan.appliedProfile.frame_generation_enabled &&
            unavailableEnablePlan.appliedProfile.base_fps_cap == 48 &&
            effectiveBaseFpsCap(unavailableEnablePlan.appliedProfile) == 0.0,
        "An unavailable generation enable must save its cap dormant until restart");

    next = current;
    next.flow_scale = 0.75F;
    decision = classifyProfileUpdate(current, next, 3, true);
    expect(decision.action ==
            ProfileUpdateAction::DeferUntilSwapchainRecreation &&
            decision.frameGenerationBackendChanged &&
            decision.swapchainRecreationDeferred,
        "Flow-scale changes alter backend model construction");
    expect(liveProfileResourceRecreationAvailable(decision, true) &&
            !liveProfileResourceRecreationAvailable(decision, false),
        "Flow-scale recreation must require retained frame-generation resources");

    next = current;
    next.performance_mode = true;
    decision = classifyProfileUpdate(current, next, 3, true);
    expect(decision.action ==
            ProfileUpdateAction::DeferUntilSwapchainRecreation &&
            decision.frameGenerationBackendChanged &&
            decision.swapchainRecreationDeferred,
        "Performance-mode changes alter backend model construction");

    auto mixedDeferred = current;
    mixedDeferred.flow_scale = 0.75F;
    mixedDeferred.base_fps_cap = 47;
    auto mixedPlan = planProfileUpdate(current, mixedDeferred, 3, true);
    expect(mixedPlan.decision.action == ProfileUpdateAction::ApplyLive &&
            mixedPlan.decision.swapchainRecreationDeferred &&
            mixedPlan.appliedProfile.flow_scale == current.flow_scale &&
            mixedPlan.appliedProfile.base_fps_cap == 47,
        "A pending flow-scale change blocked an unrelated live cap");

    auto laterLiveChange = mixedDeferred;
    laterLiveChange.target_fps = 144;
    mixedPlan = planProfileUpdate(
        mixedPlan.appliedProfile, laterLiveChange, 3, true
    );
    expect(mixedPlan.decision.action == ProfileUpdateAction::ApplyLive &&
            mixedPlan.decision.swapchainRecreationDeferred &&
            mixedPlan.appliedProfile.flow_scale == current.flow_scale &&
            mixedPlan.appliedProfile.target_fps == 144,
        "A retained recreation change blocked a later live target update");

    auto mixedDisabled = mixedDeferred;
    mixedDisabled.frame_generation_enabled = false;
    mixedPlan = planProfileUpdate(current, mixedDisabled, 3, true);
    expect(mixedPlan.decision.action == ProfileUpdateAction::ApplyLive &&
            !mixedPlan.appliedProfile.frame_generation_enabled &&
            mixedPlan.decision.swapchainRecreationDeferred,
        "A pending recreation change blocked the live generation-off switch");
    mixedPlan = planProfileUpdate(
        mixedPlan.appliedProfile, mixedDeferred, 3, true
    );
    expect(mixedPlan.decision.action == ProfileUpdateAction::ApplyLive &&
            mixedPlan.appliedProfile.frame_generation_enabled &&
            mixedPlan.decision.swapchainRecreationDeferred,
        "A pending recreation change blocked live generation re-enable");

    auto revertedDeferred = mixedDeferred;
    revertedDeferred.flow_scale = current.flow_scale;
    mixedPlan = planProfileUpdate(current, revertedDeferred, 3, true);
    expect(mixedPlan.decision.action == ProfileUpdateAction::ApplyLive &&
            !mixedPlan.decision.swapchainRecreationDeferred &&
            !mixedPlan.decision.processRestartDeferred,
        "Reverting a pending recreation field did not clear its deferral");

    auto gpuAndCap = current;
    gpuAndCap.gpu = "1002:164e";
    gpuAndCap.base_fps_cap = 55;
    mixedPlan = planProfileUpdate(current, gpuAndCap, 3, true);
    expect(mixedPlan.decision.action == ProfileUpdateAction::ApplyLive &&
            mixedPlan.decision.processRestartDeferred &&
            mixedPlan.appliedProfile.gpu == current.gpu &&
            mixedPlan.appliedProfile.base_fps_cap == 55,
        "A process-static GPU change blocked an unrelated live cap");

    auto gpuFlowAndCap = gpuAndCap;
    gpuFlowAndCap.flow_scale = 0.75F;
    mixedPlan = planProfileUpdate(current, gpuFlowAndCap, 3, true);
    expect(mixedPlan.decision.action == ProfileUpdateAction::ApplyLive &&
            mixedPlan.decision.swapchainRecreationDeferred &&
            mixedPlan.decision.processRestartDeferred &&
            mixedPlan.appliedProfile.gpu == current.gpu &&
            mixedPlan.appliedProfile.flow_scale == current.flow_scale &&
            mixedPlan.appliedProfile.base_fps_cap == 55,
        "Independent recreation and process deferrals were not both retained");

    next = current;
    next.ultra_performance = true;
    expect(ls::effectiveFlowScale(next) ==
            ls::GameConfDefaults::ultraPerformanceFlowScale &&
            ls::effectivePerformanceMode(next),
        "Ultra Performance must force 70% flow and the lighter model");
    decision = classifyProfileUpdate(current, next, 3, true);
    expect(decision.action ==
            ProfileUpdateAction::DeferUntilProcessRestart &&
            decision.processRestartDeferred &&
            !decision.swapchainRecreationDeferred &&
            !liveProfileResourceRecreationAvailable(decision, true),
        "Ultra Performance changes must never apply to a live context");
    next.scaling_enabled = true;
    decision = classifyProfileUpdate(current, next, 3, true);
    expect(decision.spatialScalingChanged &&
            decision.processRestartDeferred &&
            !liveProfileResourceRecreationAvailable(decision, true),
        "A process-static edit must suppress combined forced recreation");
    expect(ls::effectiveScalingMethod(next) ==
            ls::ScalingMethod::Mako,
        "Ultra Performance must select MAKO Scaler when scaling starts");

    auto runningUltra = current;
    runningUltra.ultra_performance = true;
    runningUltra.flow_scale = ls::GameConfDefaults::ultraPerformanceFlowScale;
    runningUltra.performance_mode = true;
    runningUltra.scaling_enabled = true;
    runningUltra.scaling_method = ls::ScalingMethod::Ls1Performance;
    expect(ls::effectiveScalingMethod(runningUltra) ==
            ls::ScalingMethod::Mako,
        "A running Ultra Performance profile must use MAKO Scaler");
    auto savedUltraScalerChoice = runningUltra;
    savedUltraScalerChoice.scaling_method = ls::ScalingMethod::Ls1;
    const auto savedUltraScalerPlan = planProfileUpdate(
        runningUltra, savedUltraScalerChoice, 2, true, true
    );
    expect(savedUltraScalerPlan.decision.action ==
            ProfileUpdateAction::NoRuntimeChange &&
            savedUltraScalerPlan.appliedProfile.scaling_method ==
                ls::ScalingMethod::Ls1,
        "Ultra Performance must preserve dormant model choices without rebuilding");
    auto updatedRunningUltra = runningUltra;
    updatedRunningUltra.target_fps = 120;
    decision = classifyProfileUpdate(runningUltra, updatedRunningUltra, 2, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.generationPolicyChanged &&
            !decision.processRestartDeferred,
        "Compatible scheduler changes must remain live inside Ultra Performance");
    updatedRunningUltra.adaptive_max_multiplier = 4;
    decision = classifyProfileUpdate(runningUltra, updatedRunningUltra, 2, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.swapchainRecreationDeferred &&
            decision.generatedFrameCapacityExceeded &&
            liveProfileResourceRecreationAvailable(decision, true),
        "Ultra Performance capacity growth must preserve live policy while requesting recreation");

    next = current;
    next.scaling_enabled = true;
    decision = classifyProfileUpdate(current, next, 3, true);
    expect(decision.action ==
            ProfileUpdateAction::DeferUntilProcessRestart &&
            decision.spatialScalingChanged &&
            decision.processRestartDeferred &&
            !decision.swapchainRecreationDeferred,
        "Scaling Engine enablement must require a process restart");
    expect(!liveProfileResourceRecreationAvailable(decision, false),
        "A swapchain recreation must not satisfy Scaling Engine provisioning");

    auto nativeScalingEngine = current;
    nativeScalingEngine.scaling_enabled = true;
    nativeScalingEngine.scaling_method = ls::ScalingMethod::Native;
    nativeScalingEngine.scaling_factor = 1.5F;
    decision = classifyProfileUpdate(current, nativeScalingEngine, 3, true);
    expect(decision.action ==
            ProfileUpdateAction::DeferUntilProcessRestart &&
            decision.processRestartDeferred &&
            !decision.swapchainRecreationDeferred &&
            nativeScalingEngine.frame_generation_enabled,
        "Native Scaling Engine activation must retain FG without a redundant live recreation");
    auto dormantScalingChoice = current;
    dormantScalingChoice.scaling_method = ls::ScalingMethod::Ls1;
    dormantScalingChoice.scaling_factor = 2.0F;
    dormantScalingChoice.scaling_sharpness = 0.75F;
    decision = classifyProfileUpdate(current, dormantScalingChoice, 3, true);
    expect(decision.action == ProfileUpdateAction::NoRuntimeChange &&
            !decision.spatialScalingChanged &&
            !decision.swapchainRecreationDeferred,
        "Dormant scaler choices must save without disrupting an engine-off process");
    auto makoScalingEngine = nativeScalingEngine;
    makoScalingEngine.scaling_method = ls::ScalingMethod::Mako;
    const auto dormantModelPlan = planProfileUpdate(
        nativeScalingEngine, makoScalingEngine, 3, true
    );
    decision = dormantModelPlan.decision;
    expect(decision.action == ProfileUpdateAction::NoRuntimeChange &&
            !decision.spatialScalingChanged &&
            decision.spatialScalingDormantUpdate &&
            !decision.swapchainRecreationDeferred &&
            dormantModelPlan.appliedProfile.scaling_method ==
                ls::ScalingMethod::Mako &&
            makoScalingEngine.frame_generation_enabled,
        "An inactive scaler model change must save without recreating WSI or FG");
    decision = planProfileUpdate(
        nativeScalingEngine, makoScalingEngine, 3, true, true
    ).decision;
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.spatialScalingChanged &&
            !decision.spatialScalingDormantUpdate &&
            decision.spatialScalingLiveRebuild &&
            !decision.swapchainRecreationDeferred &&
            !liveProfileResourceRecreationAvailable(decision, true),
        "A provisioned scaler must switch Native-to-MAKO inside its private context without WSI recreation");

    LiveProfileResourceRecreation resourceRecreation;
    const auto resourceChangeStarted =
        LiveProfileResourceRecreation::Clock::time_point{};
    resourceRecreation.update(
        nativeScalingEngine, makoScalingEngine, 7, resourceChangeStarted
    );
    expect(resourceRecreation.pending() && resourceRecreation.armed(),
        "A changed resource profile must arm one live recreation signal");
    expect(resourceRecreation.signalAfterSuccessfulPresent(
            resourceChangeStarted) == 7,
        "A discrete scaler topology change must use the next successful present");
    expect(resourceRecreation.pending() && !resourceRecreation.armed() &&
            !resourceRecreation.signalAfterSuccessfulPresent(
                resourceChangeStarted),
        "A resource request must emit only one out-of-date signal");
    resourceRecreation.update(nativeScalingEngine, makoScalingEngine, 8,
        resourceChangeStarted + std::chrono::seconds(1));
    expect(!resourceRecreation.armed(),
        "Polling the same pending resource profile must not rearm its signal");
    auto differentScalingRequest = makoScalingEngine;
    differentScalingRequest.scaling_method = ls::ScalingMethod::Ls1;
    resourceRecreation.update(nativeScalingEngine, differentScalingRequest, 9,
        resourceChangeStarted + std::chrono::seconds(1));
    expect(resourceRecreation.armed() &&
            resourceRecreation.signalAfterSuccessfulPresent(
                resourceChangeStarted + std::chrono::seconds(1)) == 9,
        "A different scaler method must receive one immediate fresh signal");
    resourceRecreation.update(nativeScalingEngine, nativeScalingEngine, 10,
        resourceChangeStarted + std::chrono::seconds(2));
    expect(!resourceRecreation.pending() && !resourceRecreation.armed(),
        "Returning to the active resource profile must cancel recreation");

    auto gamescopeFactorRequest = nativeScalingEngine;
    gamescopeFactorRequest.scaling_factor = 2.0F;
    const auto gamescopeFactorDecision = planProfileUpdate(
        nativeScalingEngine, gamescopeFactorRequest, 3, true, true
    ).decision;
    expect(guardedLiveProfileResourceRecreationAvailable(
            gamescopeFactorDecision, true, true, true, true, true
        ),
        "A maintenance1-fenced Gamescope resource owner must request recreation for an extent change");
    expect(!guardedLiveProfileResourceRecreationAvailable(
            gamescopeFactorDecision, true, true, true, false, false
        ),
        "A capability-only Gamescope role must not request recreation for an extent change");
    expect(!guardedLiveProfileResourceRecreationAvailable(
            gamescopeFactorDecision, true, false, true, true, true
        ),
        "A Gamescope extent change must remain deferred without retirement proof");

    auto combinedFixedCurrent = nativeScalingEngine;
    combinedFixedCurrent.scaling_method = ls::ScalingMethod::Mako;
    combinedFixedCurrent.adaptive = false;
    combinedFixedCurrent.multiplier = 2;
    combinedFixedCurrent.adaptive_max_multiplier = 2;
    auto combinedFixedRequest = combinedFixedCurrent;
    combinedFixedRequest.scaling_factor = 2.0F;
    combinedFixedRequest.multiplier = 3;
    const auto combinedFixedPlan = planProfileUpdate(
        combinedFixedCurrent, combinedFixedRequest, 1, true, true, true
    );
    expect(combinedFixedPlan.decision.action ==
                ProfileUpdateAction::ApplyLive &&
            combinedFixedPlan.decision.spatialScalingChanged &&
            combinedFixedPlan.decision.generatedFrameCapacityExceeded &&
            combinedFixedPlan.decision.frameGenerationPrivateRebuild &&
            combinedFixedPlan.decision.swapchainRecreationDeferred &&
            combinedFixedPlan.appliedProfile.scaling_factor ==
                combinedFixedCurrent.scaling_factor &&
            combinedFixedPlan.appliedProfile.multiplier ==
                combinedFixedCurrent.multiplier &&
            generatedFrameCapacityForProfile(combinedFixedRequest) == 2,
        "A combined factor and Fixed 3x update must retain both old active shapes until their safe transitions");
    expect(guardedLiveProfileResourceRecreationAvailable(
            combinedFixedPlan.decision, true, true, true, true, true
        ) && !guardedLiveProfileResourceRecreationAvailable(
            combinedFixedPlan.decision, true, true, true, false, false
        ),
        "Only the Gamescope spatial resource owner may request recreation for a combined factor and Fixed update");

    auto combinedAdaptiveRequest = combinedFixedRequest;
    combinedAdaptiveRequest.scaling_factor = 1.5F;
    combinedAdaptiveRequest.adaptive = true;
    combinedAdaptiveRequest.adaptive_max_multiplier = 4;
    const auto combinedAdaptivePlan = planProfileUpdate(
        combinedFixedRequest, combinedAdaptiveRequest, 2, true, true, true
    );
    expect(combinedAdaptivePlan.decision.action ==
                ProfileUpdateAction::ApplyLive &&
            combinedAdaptivePlan.decision.spatialScalingChanged &&
            combinedAdaptivePlan.decision.generatedFrameCapacityExceeded &&
            combinedAdaptivePlan.decision.frameGenerationPrivateRebuild &&
            combinedAdaptivePlan.decision.swapchainRecreationDeferred &&
            !combinedAdaptivePlan.appliedProfile.adaptive &&
            combinedAdaptivePlan.appliedProfile.scaling_factor == 2.0F &&
            generatedFrameCapacityForProfile(combinedAdaptiveRequest) == 3,
        "A combined factor and Fixed-to-Adaptive 4x update must wait atomically for the required resource shapes");
    expect(guardedLiveProfileResourceRecreationAvailable(
            combinedAdaptivePlan.decision, true, true, true, true, true
        ) && !guardedLiveProfileResourceRecreationAvailable(
            combinedAdaptivePlan.decision, true, true, true, false, false
        ),
        "A combined Adaptive capacity change must emit only the spatial owner's recreation request");

    auto fixedCapacityOnlyRequest = combinedFixedCurrent;
    fixedCapacityOnlyRequest.multiplier = 3;
    const auto fixedCapacityOnlyPlan = planProfileUpdate(
        combinedFixedCurrent, fixedCapacityOnlyRequest, 1, true, true, true
    );
    expect(fixedCapacityOnlyPlan.decision.frameGenerationPrivateRebuild &&
            !fixedCapacityOnlyPlan.decision.spatialScalingChanged &&
            !guardedLiveProfileResourceRecreationAvailable(
                fixedCapacityOnlyPlan.decision, true, true, true, true, true
            ),
        "A Fixed capacity-only change must remain private and never request game-owned recreation");

    auto gamescopeFrameGenerationRequest = current;
    gamescopeFrameGenerationRequest.flow_scale = 0.75F;
    const auto gamescopeFrameGenerationDecision = planProfileUpdate(
        current, gamescopeFrameGenerationRequest, 2, true, false, false
    ).decision;
    expect(!guardedLiveProfileResourceRecreationAvailable(
            gamescopeFrameGenerationDecision, true, true, true, true, true
        ),
        "Gamescope frame-generation resources must not provoke an application-visible recreation");
    expect(guardedLiveProfileResourceRecreationAvailable(
            gamescopeFrameGenerationDecision, true, true, false, false, false
        ),
        "A compatible non-Gamescope context must retain the guarded fallback recreation path");

    auto frameGenerationBackendRequest = current;
    frameGenerationBackendRequest.flow_scale = 0.75F;
    frameGenerationBackendRequest.performance_mode = true;
    resourceRecreation.update(current, frameGenerationBackendRequest, 11,
        resourceChangeStarted + std::chrono::seconds(3));
    expect(resourceRecreation.armed() &&
            resourceRecreation.signalAfterSuccessfulPresent(
                resourceChangeStarted + std::chrono::seconds(3) +
                    LiveProfileResourceRecreation::quietPeriod) == 11,
        "Flow-scale and model changes must share the live recreation boundary");

    const auto privateBackendPlan = planProfileUpdate(
        current, frameGenerationBackendRequest, 2, true, false, true
    );
    expect(privateBackendPlan.decision.action ==
                ProfileUpdateAction::ApplyLive &&
            privateBackendPlan.decision.frameGenerationPrivateRebuild &&
            !privateBackendPlan.decision.swapchainRecreationDeferred &&
            privateBackendPlan.appliedProfile.flow_scale ==
                current.flow_scale &&
            privateBackendPlan.appliedProfile.performance_mode ==
                current.performance_mode,
        "Flow Scale and model changes must prepare private resources without marking them active early");

    auto scalingParameterCurrent = current;
    scalingParameterCurrent.scaling_enabled = true;
    scalingParameterCurrent.scaling_method = ls::ScalingMethod::Mako;
    scalingParameterCurrent.scaling_factor = 1.5F;
    auto scalingParameterRequest = scalingParameterCurrent;
    scalingParameterRequest.scaling_factor = 2.0F;
    resourceRecreation.update(
        scalingParameterCurrent, scalingParameterRequest, 13,
        resourceChangeStarted + std::chrono::seconds(5)
    );
    expect(!resourceRecreation.signalAfterSuccessfulPresent(
            resourceChangeStarted + std::chrono::seconds(5) +
                LiveProfileResourceRecreation::quietPeriod -
                std::chrono::milliseconds(1)) &&
            resourceRecreation.signalAfterSuccessfulPresent(
                resourceChangeStarted + std::chrono::seconds(5) +
                    LiveProfileResourceRecreation::quietPeriod) == 13,
        "Numeric scaling controls must retain recreation debouncing");

    auto capacityRequest = current;
    capacityRequest.adaptive_max_multiplier = 4;
    resourceRecreation.update(current, capacityRequest, 12,
        resourceChangeStarted + std::chrono::seconds(4));
    expect(resourceRecreation.armed() &&
            resourceRecreation.signalAfterSuccessfulPresent(
                resourceChangeStarted + std::chrono::seconds(4) +
                    LiveProfileResourceRecreation::quietPeriod) == 12,
        "Generated-capacity growth must share the live recreation boundary");
    const auto capacityLiveProfile = planProfileUpdate(
        current, capacityRequest,
        generatedFrameCapacityForActivePolicy(current), true
    ).appliedProfile;
    expect(capacityLiveProfile.adaptive == current.adaptive &&
            capacityLiveProfile.multiplier == current.multiplier &&
            capacityLiveProfile.adaptive_max_multiplier ==
                current.adaptive_max_multiplier,
        "Pending generated capacity must retain the active scheduling shape");

    auto scalingCurrent = current;
    scalingCurrent.scaling_enabled = true;
    scalingCurrent.scaling_method = ls::ScalingMethod::Mako;
    scalingCurrent.scaling_factor = 1.5F;
    next = scalingCurrent;
    next.scaling_factor = 2.0F;
    decision = classifyProfileUpdate(scalingCurrent, next, 3, true);
    expect(decision.action ==
            ProfileUpdateAction::DeferUntilSwapchainRecreation &&
            decision.spatialScalingChanged,
        "Scaling extent changes must not mutate a live swapchain");

    next = scalingCurrent;
    next.scaling_sharpness = 0.75F;
    const auto dormantSharpnessPlan = planProfileUpdate(
        scalingCurrent, next, 3, true
    );
    decision = dormantSharpnessPlan.decision;
    expect(decision.action == ProfileUpdateAction::NoRuntimeChange &&
            !decision.spatialScalingChanged &&
            decision.spatialScalingDormantUpdate &&
            !decision.swapchainRecreationDeferred &&
            dormantSharpnessPlan.appliedProfile.scaling_sharpness == 0.75F,
        "Inactive scaler sharpness must save without a WSI recreation");
    decision = planProfileUpdate(
        scalingCurrent, next, 3, true, true
    ).decision;
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.spatialScalingLiveRebuild &&
            !decision.swapchainRecreationDeferred &&
            !liveProfileResourceRecreationAvailable(decision, true),
        "A provisioned scaler must apply sharpness through a private rebuild without WSI recreation");

    // Anti-aliasing is a MAKO Scaler stage: toggling it rebuilds only the
    // private scaler, and the applied profile keeps the old choice until
    // that rebuild commits it.
    next = scalingCurrent;
    next.scaling_anti_aliasing = true;
    const auto antiAliasingPlan = planProfileUpdate(
        scalingCurrent, next, 3, true, true
    );
    expect(antiAliasingPlan.decision.action == ProfileUpdateAction::ApplyLive &&
            antiAliasingPlan.decision.spatialScalingLiveRebuild &&
            !antiAliasingPlan.decision.swapchainRecreationDeferred &&
            !antiAliasingPlan.appliedProfile.scaling_anti_aliasing &&
            !(recreatedProfileResourceKey(scalingCurrent) ==
                recreatedProfileResourceKey(next)),
        "MAKO Scaler anti-aliasing must apply through a private rebuild without WSI recreation");
    const auto dormantAntiAliasingPlan = planProfileUpdate(
        scalingCurrent, next, 3, true
    );
    expect(dormantAntiAliasingPlan.decision.spatialScalingDormantUpdate &&
            !dormantAntiAliasingPlan.decision.swapchainRecreationDeferred &&
            dormantAntiAliasingPlan.appliedProfile.scaling_anti_aliasing,
        "Anti-aliasing for an inactive scaler must save without a WSI recreation");
    // Under LS1 the saved choice is dormant: it applies at once and must not
    // rebuild, and therefore retranslate, the active LS1 model.
    auto ls1Current = scalingCurrent;
    ls1Current.scaling_method = ls::ScalingMethod::Ls1;
    next = ls1Current;
    next.scaling_anti_aliasing = true;
    const auto ls1AntiAliasingPlan = planProfileUpdate(
        ls1Current, next, 3, true, true
    );
    expect(ls1AntiAliasingPlan.decision.action ==
                ProfileUpdateAction::NoRuntimeChange &&
            !ls1AntiAliasingPlan.decision.spatialScalingLiveRebuild &&
            !ls1AntiAliasingPlan.decision.spatialScalingChanged &&
            ls1AntiAliasingPlan.appliedProfile.scaling_anti_aliasing &&
            recreatedProfileResourceKey(ls1Current) ==
                recreatedProfileResourceKey(next),
        "LS1 must keep a saved anti-aliasing choice dormant without rebuilding its model");
    // Switching from LS1 to MAKO Scaler then applies that saved choice.
    auto ls1WithAntiAliasing = next;
    next.scaling_method = ls::ScalingMethod::Mako;
    expect(planProfileUpdate(ls1WithAntiAliasing, next, 3, true, true)
                .decision.spatialScalingLiveRebuild &&
            !(recreatedProfileResourceKey(ls1WithAntiAliasing) ==
                recreatedProfileResourceKey(next)),
        "Selecting MAKO Scaler must rebuild it with the saved anti-aliasing choice");
    // Ultra Performance would select MAKO Scaler, but it waits for a game
    // restart, so the dormant choice under LS1 must not rebuild anything.
    auto ls1UltraNext = ls1WithAntiAliasing;
    ls1UltraNext.ultra_performance = true;
    const auto ls1UltraPlan = planProfileUpdate(
        ls1WithAntiAliasing, ls1UltraNext, 3, true, true
    );
    expect(ls1UltraPlan.decision.processRestartDeferred &&
            !ls1UltraPlan.decision.spatialScalingLiveRebuild &&
            !ls1UltraPlan.decision.spatialScalingChanged,
        "A deferred Ultra Performance toggle must not rebuild LS1 for dormant anti-aliasing");

    next = scalingCurrent;
    next.scaling_factor = 2.0F;
    decision = planProfileUpdate(
        scalingCurrent, next, 3, true, true
    ).decision;
    expect(decision.action ==
            ProfileUpdateAction::DeferUntilSwapchainRecreation &&
            !decision.spatialScalingLiveRebuild &&
            decision.swapchainRecreationDeferred,
        "A factor change must remain extent-bound even when private model rebuilding is available");

    next = scalingCurrent;
    next.scaling_supersampling = true;
    const auto supersamplingPlan = planProfileUpdate(
        scalingCurrent, next, 3, true, true
    );
    expect(supersamplingPlan.decision.action ==
                ProfileUpdateAction::DeferUntilSwapchainRecreation &&
            supersamplingPlan.decision.swapchainRecreationDeferred &&
            !supersamplingPlan.appliedProfile.scaling_supersampling,
        "An effective supersampling toggle must remain extent-bound until guarded recreation");
    const auto nativeVariableSupersamplingPlan = planProfileUpdate(
        scalingCurrent, next, 3, true, false, false, true, false, false
    );
    expect(nativeVariableSupersamplingPlan.decision.action ==
                ProfileUpdateAction::DeferUntilSwapchainRecreation &&
            nativeVariableSupersamplingPlan.decision.
                swapchainRecreationDeferred &&
            !nativeVariableSupersamplingPlan.decision.
                spatialScalingDormantUpdate &&
            !nativeVariableSupersamplingPlan.appliedProfile.
                scaling_supersampling,
        "A supported native variable surface must recreate when supersampling can activate scaling");
    const auto fixedSupersamplingNoOp = planProfileUpdate(
        scalingCurrent, next, 3, true, true, false, true, false, true
    );
    expect(fixedSupersamplingNoOp.decision.action ==
                ProfileUpdateAction::NoRuntimeChange &&
            fixedSupersamplingNoOp.decision.
                spatialScalingEffectiveExtentUnchanged &&
            fixedSupersamplingNoOp.appliedProfile.scaling_supersampling,
        "A fixed-surface supersampling toggle must save live without replacing WSI");

    next = scalingCurrent;
    next.scaling_factor = 2.0F;
    const auto effectiveExtentNoOpPlan = planProfileUpdate(
        scalingCurrent, next, 3, true, true, false, true, true
    );
    expect(effectiveExtentNoOpPlan.decision.action ==
                ProfileUpdateAction::NoRuntimeChange &&
            effectiveExtentNoOpPlan.decision.
                spatialScalingEffectiveExtentUnchanged &&
            !effectiveExtentNoOpPlan.decision.spatialScalingChanged &&
            !effectiveExtentNoOpPlan.decision.swapchainRecreationDeferred &&
            effectiveExtentNoOpPlan.appliedProfile.scaling_factor == 2.0F,
        "A factor edit with identical effective extents must retain the live swapchain and scaler");
    auto lowerExtentOwnerCurrent = scalingCurrent;
    lowerExtentOwnerCurrent.frame_generation_enabled = false;
    auto lowerExtentOwnerNext = next;
    lowerExtentOwnerNext.frame_generation_enabled = false;
    const auto lowerExtentOwnerNoOpPlan = planProfileUpdate(
        lowerExtentOwnerCurrent, lowerExtentOwnerNext,
        0, false, false, false, true, true
    );
    expect(lowerExtentOwnerNoOpPlan.decision.action ==
                ProfileUpdateAction::NoRuntimeChange &&
            lowerExtentOwnerNoOpPlan.decision.
                spatialScalingEffectiveExtentUnchanged &&
            !lowerExtentOwnerNoOpPlan.decision.spatialScalingDormantUpdate &&
            !lowerExtentOwnerNoOpPlan.decision.swapchainRecreationDeferred &&
            lowerExtentOwnerNoOpPlan.appliedProfile.scaling_factor == 2.0F,
        "The allocation-free lower extent owner must commit the same factor no-op without recreation");

    const auto permanentlyDormantFactorPlan = planProfileUpdate(
        scalingCurrent, next, 3, true, false, false, false
    );
    expect(permanentlyDormantFactorPlan.decision.action ==
            ProfileUpdateAction::NoRuntimeChange &&
            permanentlyDormantFactorPlan.decision.spatialScalingDormantUpdate &&
            !permanentlyDormantFactorPlan.decision.spatialScalingChanged &&
            !permanentlyDormantFactorPlan.decision.swapchainRecreationDeferred &&
            permanentlyDormantFactorPlan.appliedProfile.scaling_factor == 2.0F,
        "A factor edit on an unproven split surface must remain dormant without recreating WSI");

    next = current;
    next.scaling_enabled = true;
    next.frame_generation_enabled = false;
    next.flow_scale = 0.75F;
    next.performance_mode = true;
    decision = classifyProfileUpdate(current, next, 3, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.swapchainRecreationDeferred &&
            decision.processRestartDeferred &&
            decision.spatialScalingChanged &&
            decision.frameGenerationBackendChanged &&
            decision.frameGenerationChanged,
        "A combined resource and frame-generation update must apply the safe subset and retain every deferral");

    auto liveProfile = planProfileUpdate(current, next, 3, true).appliedProfile;
    expect(!liveProfile.scaling_enabled &&
            liveProfile.scaling_factor == current.scaling_factor &&
            liveProfile.scaling_sharpness == current.scaling_sharpness &&
            liveProfile.flow_scale == current.flow_scale &&
            liveProfile.performance_mode == current.performance_mode &&
            !liveProfile.frame_generation_enabled,
        "A live projection must retain GPU resources while applying the FG switch");
    decision = classifyProfileUpdate(current, liveProfile, 3, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.frameGenerationChanged &&
            !decision.spatialScalingChanged &&
            !decision.frameGenerationBackendChanged,
        "Masking pending resource changes must expose the independent live FG update");

    auto liveCurrent = liveProfile;
    auto laterRequested = next;
    laterRequested.frame_generation_enabled = true;
    laterRequested.target_fps = 120;
    laterRequested.adaptive_stable_cadence = true;
    decision = classifyProfileUpdate(
        liveCurrent, laterRequested, 3, true
    );
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.swapchainRecreationDeferred,
        "The requested scaling change must remain pending while later live changes apply");
    liveProfile = planProfileUpdate(
        liveCurrent, laterRequested, 3, true
    ).appliedProfile;
    decision = classifyProfileUpdate(liveCurrent, liveProfile, 3, true);
    expect(decision.action == ProfileUpdateAction::ApplyLive &&
            decision.frameGenerationChanged &&
            decision.generationPolicyChanged &&
            !decision.spatialScalingChanged &&
            !decision.frameGenerationBackendChanged,
        "Pending resource changes must not block a later live FG/Adaptive update");
    expect(!liveProfile.scaling_enabled &&
            liveProfile.flow_scale == current.flow_scale &&
            liveProfile.performance_mode == current.performance_mode &&
            liveProfile.frame_generation_enabled &&
            liveProfile.target_fps == 120 &&
            liveProfile.adaptive_stable_cadence,
        "Sequential live projections must preserve current resources and newest policy");

    auto equivalentUltra = current;
    equivalentUltra.flow_scale = ls::GameConfDefaults::ultraPerformanceFlowScale;
    equivalentUltra.performance_mode = true;
    auto equivalentUltraEnabled = equivalentUltra;
    equivalentUltraEnabled.ultra_performance = true;
    decision = classifyProfileUpdate(
        equivalentUltra, equivalentUltraEnabled, 3, true
    );
    expect(decision.action == ProfileUpdateAction::DeferUntilProcessRestart &&
            decision.processRestartDeferred &&
            !decision.swapchainRecreationDeferred,
        "Ultra Performance must require restart even when model settings already match");

    next = current;
    next.name = "Renamed";
    next.active_in = {"renamed-game"};
    expect(classifyProfileUpdate(current, next, 3, true).action ==
            ProfileUpdateAction::NoRuntimeChange,
        "Profile metadata must not disturb a running context");

    auto fixed = current;
    fixed.adaptive = false;
    fixed.multiplier = 2;

    auto fixedWithDormantFourX = fixed;
    fixedWithDormantFourX.adaptive_max_multiplier = 4;
    expect(classifyProfileUpdate(
            current, fixedWithDormantFourX, 2, true).action ==
            ProfileUpdateAction::ApplyLive,
        "Adaptive-to-Fixed must ignore dormant Adaptive capacity growth");
    expect(generatedFrameCapacityForActivePolicy(fixedWithDormantFourX) == 1,
        "Fixed 2x active capacity must ignore the dormant Adaptive ceiling");

    auto adaptiveFourX = fixedWithDormantFourX;
    adaptiveFourX.adaptive = true;
    expect(classifyProfileUpdate(
            fixedWithDormantFourX, adaptiveFourX, 2, true).action ==
            ProfileUpdateAction::DeferUntilSwapchainRecreation,
        "Fixed-to-Adaptive 4x must recreate when active capacity is unavailable");
    expect(classifyProfileUpdate(
            fixedWithDormantFourX, adaptiveFourX, 3, true).action ==
            ProfileUpdateAction::ApplyLive,
        "Fixed-to-Adaptive 4x must apply when active capacity is available");
    const auto privateCapacityPlan = planProfileUpdate(
        fixedWithDormantFourX, adaptiveFourX, 2, true, false, true
    );
    expect(privateCapacityPlan.decision.action ==
                ProfileUpdateAction::ApplyLive &&
            privateCapacityPlan.decision.frameGenerationPrivateRebuild &&
            privateCapacityPlan.decision.generatedFrameCapacityExceeded &&
            !privateCapacityPlan.decision.swapchainRecreationDeferred &&
            !privateCapacityPlan.appliedProfile.adaptive,
        "Generated-capacity growth must use a private rebuild while the old policy remains active");
    expect(generatedFrameCapacityForActivePolicy(adaptiveFourX) == 3,
        "Adaptive 4x active capacity was not selected");
    const bool privateCapacityFitsThreeImageSwapchain =
        generatedFrameCapacityForActivePolicy(adaptiveFourX) <=
            generatedFrameCapacitySupportedByExistingSwapchain(3, 3);
    const auto wsiConstrainedCapacityPlan = planProfileUpdate(
        fixedWithDormantFourX, adaptiveFourX, 2, true, false,
        privateCapacityFitsThreeImageSwapchain
    );
    expect(wsiConstrainedCapacityPlan.decision.action ==
                ProfileUpdateAction::DeferUntilSwapchainRecreation &&
            !wsiConstrainedCapacityPlan.decision.frameGenerationPrivateRebuild &&
            wsiConstrainedCapacityPlan.decision.generatedFrameCapacityExceeded &&
            wsiConstrainedCapacityPlan.decision.swapchainRecreationDeferred &&
            !wsiConstrainedCapacityPlan.appliedProfile.adaptive,
        "Live generated-capacity growth must defer when private resources would exceed existing WSI headroom");
    auto adaptiveTwoX = adaptiveFourX;
    adaptiveTwoX.adaptive_max_multiplier = 2;
    auto adaptiveThreeX = adaptiveTwoX;
    adaptiveThreeX.adaptive_max_multiplier = 3;
    const bool threeXCapacityFitsFiveImageSwapchain =
        generatedFrameCapacityForActivePolicy(adaptiveThreeX) <=
            generatedFrameCapacitySupportedByExistingSwapchain(3, 5);
    const auto exactLiveGrowthRegressionPlan = planProfileUpdate(
        adaptiveTwoX, adaptiveThreeX, 1, true, false,
        threeXCapacityFitsFiveImageSwapchain
    );
    expect(exactLiveGrowthRegressionPlan.decision.action ==
                ProfileUpdateAction::ApplyLive &&
            exactLiveGrowthRegressionPlan.decision.generatedFrameCapacityExceeded &&
            exactLiveGrowthRegressionPlan.decision.frameGenerationPrivateRebuild &&
            !exactLiveGrowthRegressionPlan.decision.swapchainRecreationDeferred &&
            exactLiveGrowthRegressionPlan.appliedProfile.adaptive_max_multiplier == 2,
        "A live 2x-to-3x request must fit a five-image pool with two generated outputs, rebuild privately, and retain the active policy until replacement completes");

    auto adaptiveFiveX = adaptiveThreeX;
    adaptiveFiveX.adaptive_max_multiplier = 5;
    const bool fiveXCapacityFitsFiveImageSwapchain =
        generatedFrameCapacityForActivePolicy(adaptiveFiveX) <=
            generatedFrameCapacitySupportedByExistingSwapchain(3, 5);
    const auto trueWsiGrowthBoundaryPlan = planProfileUpdate(
        adaptiveThreeX, adaptiveFiveX, 2, true, false,
        fiveXCapacityFitsFiveImageSwapchain
    );
    expect(trueWsiGrowthBoundaryPlan.decision.action ==
                ProfileUpdateAction::DeferUntilSwapchainRecreation &&
            trueWsiGrowthBoundaryPlan.decision.generatedFrameCapacityExceeded &&
            !trueWsiGrowthBoundaryPlan.decision.frameGenerationPrivateRebuild &&
            trueWsiGrowthBoundaryPlan.appliedProfile.adaptive_max_multiplier == 3,
        "A live 3x-to-5x request must wait when four generated outputs exceed a five-image pool's two-image headroom");

    auto generationDisabled = adaptiveFourX;
    generationDisabled.frame_generation_enabled = false;
    expect(generatedFrameCapacityForActivePolicy(generationDisabled) == 0,
        "Frame Generation Off must not claim generated-image capacity");
    auto disabledCapacityEdit = generationDisabled;
    disabledCapacityEdit.adaptive_max_multiplier = 5;
    const auto disabledCapacityPlan = planProfileUpdate(
        generationDisabled, disabledCapacityEdit, 0, false
    );
    expect(!disabledCapacityPlan.decision.generatedFrameCapacityExceeded &&
            !disabledCapacityPlan.decision.swapchainRecreationDeferred,
        "Frame Generation Off must not defer a dormant capacity edit");

    auto adaptiveFourXWithLiveTarget = adaptiveFourX;
    adaptiveFourXWithLiveTarget.target_fps = 120;
    adaptiveFourXWithLiveTarget.base_fps_cap = 49;
    mixedPlan = planProfileUpdate(
        fixedWithDormantFourX, adaptiveFourXWithLiveTarget, 2, true
    );
    expect(mixedPlan.decision.action == ProfileUpdateAction::ApplyLive &&
            mixedPlan.decision.swapchainRecreationDeferred &&
            !mixedPlan.appliedProfile.adaptive &&
            mixedPlan.appliedProfile.target_fps == 120 &&
            mixedPlan.appliedProfile.base_fps_cap == 49,
        "Unavailable Adaptive capacity blocked an unrelated live cap");

    auto unavailableFixedFourX = current;
    unavailableFixedFourX.adaptive = false;
    unavailableFixedFourX.multiplier = 4;
    mixedPlan = planProfileUpdate(current, unavailableFixedFourX, 2, true);
    expect(mixedPlan.decision.action ==
                ProfileUpdateAction::DeferUntilSwapchainRecreation &&
            mixedPlan.decision.swapchainRecreationDeferred &&
            mixedPlan.appliedProfile.adaptive &&
            mixedPlan.appliedProfile.multiplier == 4,
        "A dormant Fixed multiplier was misclassified as active while its mode switch waited");

    next = current;
    expect(classifyProfileUpdate(fixed, next, 1, true).action ==
            ProfileUpdateAction::DeferUntilSwapchainRecreation,
        "Fixed-to-Adaptive must recreate when the fixed context lacks Adaptive capacity");
    const auto fixedToAdaptive = classifyProfileUpdate(
        fixed, next, 2, true
    );
    expect(fixedToAdaptive.action == ProfileUpdateAction::ApplyLive &&
            profileUpdateInvalidatesTransientGenerationRecovery(
                fixedToAdaptive),
        "Fixed-to-Adaptive must apply live with fresh recovery when shared capacity is available");

    next = fixed;
    next.multiplier = 3;
    expect(classifyProfileUpdate(fixed, next, 1, true).action ==
            ProfileUpdateAction::DeferUntilSwapchainRecreation,
        "Fixed multiplier growth must recreate when shared capacity is unavailable");
    expect(classifyProfileUpdate(fixed, next, 2, true).action ==
            ProfileUpdateAction::ApplyLive,
        "Fixed multiplier changes must apply live within shared capacity");

    auto fixedThreeX = fixed;
    fixedThreeX.multiplier = 3;
    const auto fixedThreeToTwo = planProfileUpdate(
        fixedThreeX, fixed, 2, true
    );
    expect(fixedThreeToTwo.decision.action == ProfileUpdateAction::ApplyLive &&
            fixedThreeToTwo.decision.fixedMultiplierChanged &&
            profileUpdateInvalidatesTransientGenerationRecovery(
                fixedThreeToTwo.decision) &&
            !fixedThreeToTwo.decision.swapchainRecreationDeferred &&
            fixedThreeToTwo.appliedProfile.multiplier == 2,
        "Fixed 3x-to-2x must apply live with fresh recovery and no recreation");

    expect(generatedFrameCapacityForProfile(fixed) == 2,
        "Fixed 2x should reserve the configured Adaptive 3x capacity");
    auto unprovisioned = fixed;
    unprovisioned.frame_generation_provisioned = false;
    expect(generatedFrameCapacityForProfile(unprovisioned) == 0 &&
            generatedFrameCapacityForActivePolicy(unprovisioned) == 0 &&
            !effectiveFrameGenerationEnabled(unprovisioned, std::nullopt),
        "an unprovisioned profile must own no generated-frame work");
    auto fixedUltra = fixed;
    fixedUltra.ultra_performance = true;
    expect(generatedFrameCapacityForProfile(fixedUltra) == 1,
        "Fixed 2x Ultra Performance must allocate only its active output");
    fixedUltra.adaptive = true;
    expect(generatedFrameCapacityForProfile(fixedUltra) == 2,
        "Adaptive 3x Ultra Performance must allocate only its active ceiling");
    auto makoFgUltra = fixedUltra;
    makoFgUltra.frame_generation_model = ls::FrameGenerationModel::MakoFg;
    makoFgUltra.adaptive = false;
    expect(generatedFrameCapacityForProfile(makoFgUltra) == 1,
        "MAKO FG Ultra Performance must also allocate only its active output");
    expect(fixedGeneratedFrameCount(2, 2) == 1,
        "Fixed 2x must schedule one frame even with two reserved outputs");
    expect(fixedGeneratedFrameCount(3, 2) == 2,
        "Fixed 3x must use two reserved outputs");
    fixed.multiplier = 4;
    expect(generatedFrameCapacityForProfile(fixed) == 3,
        "Fixed 4x should reserve its larger Fixed capacity");
    expect(fixedGeneratedFrameCount(4, 3) == 3,
        "Fixed 4x must use three reserved outputs");
    fixed.multiplier = 5;
    expect(generatedFrameCapacityForProfile(fixed) == 4,
        "Fixed 5x should reserve its fourth generated output");
    expect(fixedGeneratedFrameCount(5, 4) == 4,
        "Fixed 5x must use four reserved outputs");

    {
        auto zink = adaptiveProfile();
        zink.adaptive = false;
        zink.frame_generation_provisioned = true;
        expect(zinkRefreshLimitedBaseFpsCap(zink, 120) == 60.0,
            "Uncapped Fixed 2x on Zink must pace at the refresh-limited rate");
        zink.multiplier = 3;
        expect(zinkRefreshLimitedBaseFpsCap(zink, 120) == 40.0 &&
                zinkRefreshLimitedBaseFpsCap(zink, 144) == 48.0,
            "The refresh-limited Zink cap must follow the multiplier and refresh");
        expect(zinkRefreshLimitedBaseFpsCap(zink, std::nullopt) == 0.0 &&
                zinkRefreshLimitedBaseFpsCap(zink, 0) == 0.0,
            "An unknown refresh must keep Fixed's configured pacing");
        auto capped = zink;
        capped.base_fps_cap = 50;
        expect(zinkRefreshLimitedBaseFpsCap(capped, 120) == 0.0,
            "An explicit Real FPS Limit must stay authoritative");
        auto adaptive = zink;
        adaptive.adaptive = true;
        expect(zinkRefreshLimitedBaseFpsCap(adaptive, 120) == 0.0,
            "Adaptive without an accepted cadence must keep its own pacing");
        auto recovery = zink;
        recovery.dynamic_cadence_recovery = true;
        expect(zinkRefreshLimitedBaseFpsCap(recovery, 120) == 0.0,
            "Dynamic Cadence Recovery must keep the native rate measurable");
        auto native = zink;
        native.multiplier = 1;
        expect(zinkRefreshLimitedBaseFpsCap(native, 120) == 0.0,
            "Without generated frames there is no refresh-limited cap");
        auto disabled = zink;
        disabled.frame_generation_enabled = false;
        expect(zinkRefreshLimitedBaseFpsCap(disabled, 120) == 0.0,
            "Disabled Frame Generation must keep native pacing");
        auto threshold = zink;
        threshold.frame_generation_refresh_threshold = 120;
        expect(zinkRefreshLimitedBaseFpsCap(threshold, 120) == 0.0 &&
                zinkRefreshLimitedBaseFpsCap(threshold, 144) == 48.0,
            "The refresh threshold must disable the cap with Frame Generation");
    }

    {
        auto fractional = adaptiveProfile();
        fractional.frame_generation_provisioned = true;
        fractional.adaptive_stable_cadence = true;
        fractional.adaptive_max_multiplier = 5;
        AdaptiveSchedulerSnapshot accepted{
            .phase = AdaptiveSchedulerPhase::StableCadence,
            .generationLimit = 4,
            .validatedGenerationLimit = 4,
            .stableCadenceLimit = 1,
        };
        const auto cap = [&](const ls::GameConf& profile,
                const AdaptiveSchedulerSnapshot& snapshot,
                const std::optional<uint32_t> refresh = 120) {
            return zinkRefreshLimitedBaseFpsCap(
                profile, refresh, snapshot, true, false);
        };
        for (const uint32_t refresh : {60U, 90U, 120U, 144U, 240U}) {
            fractional.target_fps = refresh;
            for (size_t multiplier = 2; multiplier <= 5; ++multiplier) {
                accepted.stableCadenceLimit = multiplier - 1;
                expect(cap(fractional, accepted, refresh) ==
                        static_cast<double>(refresh) / multiplier,
                    "The accepted Fractional cadence, not validated capacity or Fixed multiplier, owns the Zink cap");
            }
        }
        fractional.target_fps = 120;
        accepted.stableCadenceLimit = 1;
        expect(cap(fractional, accepted) == 60.0 &&
                cap(fractional, accepted, std::nullopt) == 0.0 &&
                cap(fractional, accepted, 0) == 0.0 &&
                cap(fractional, accepted, 90) == 0.0 &&
                zinkRefreshLimitedBaseFpsCap(
                    fractional, 120, accepted, false, false) == 0.0 &&
                zinkRefreshLimitedBaseFpsCap(
                    fractional, 120, accepted, true, true) == 0.0,
            "Unknown/mismatched refresh, other transports and acquire recovery must not gain an Adaptive Zink cap");
        for (const auto phase : {AdaptiveSchedulerPhase::Uninitialized,
                AdaptiveSchedulerPhase::HistoryWarmup,
                AdaptiveSchedulerPhase::Stabilizing,
                AdaptiveSchedulerPhase::DiscontinuityRecovery,
                AdaptiveSchedulerPhase::RescueMeasurement,
                AdaptiveSchedulerPhase::RearmCooldown,
                AdaptiveSchedulerPhase::RampEvaluation,
                AdaptiveSchedulerPhase::Active,
                AdaptiveSchedulerPhase::NativeCadenceProbe,
                AdaptiveSchedulerPhase::NearTargetNative}) {
            auto snapshot = accepted;
            snapshot.phase = phase;
            expect(cap(fractional, snapshot) == 0.0,
                "An Adaptive phase without an accepted active cadence must release the Zink cap");
        }
        for (size_t guard = 0; guard < 8; ++guard) {
            auto snapshot = accepted;
            switch (guard) {
                case 0: snapshot.stableCadenceLimit.reset(); break;
                case 1: snapshot.stableCadenceLimit = 0; break;
                case 2: snapshot.stableCadenceLimit = 5; break;
                case 3: snapshot.validatedGenerationLimit = 0; break;
                case 4: snapshot.generationLimit = 0; break;
                case 5: snapshot.stableCadenceEvaluationActive = true; break;
                case 6: snapshot.efficiencyProbeGenerationLimit = 1; break;
                case 7: snapshot.targetOutputClockActive = true; break;
            }
            expect(cap(fractional, snapshot) == 0.0,
                "Missing/invalid cadence, unvalidated work and active probes must release the Zink cap");
        }
        auto comparison = accepted;
        comparison.stableCadenceLimit = 2;
        comparison.pacedLoadValidationPending = true;
        expect(cap(fractional, comparison) == 40.0,
            "Applied integer-pacing validation must retain the accepted Zink cap while measuring it");
        comparison.efficiencyProbeGenerationLimit = 1;
        comparison.targetOutputClockActive = true;
        expect(cap(fractional, comparison) == 60.0,
            "The planned adjacent-load comparison must use its lower integer cap");
        comparison.pacedLoadValidationPending = false;
        expect(cap(fractional, comparison) == 0.0,
            "Ordinary efficiency probes must not inherit an integer source cap");
        comparison.pacedLoadValidationPending = true;
        comparison.efficiencyProbeGenerationLimit = 0;
        expect(cap(fractional, comparison) == 0.0,
            "Native-rate probes must not inherit an integer source cap");
        for (size_t guard = 0; guard < 9; ++guard) {
            auto profile = fractional;
            switch (guard) {
                case 0: profile.base_fps_cap = 55; break;
                case 1: profile.adaptive_auto_base_fps_cap = true; break;
                case 2: profile.adaptive_stable_cadence = false; break;
                case 3: profile.dynamic_cadence_recovery = true; break;
                case 4: profile.frame_generation_enabled = false; break;
                case 5: profile.frame_generation_provisioned = false; break;
                case 6: profile.frame_generation_refresh_threshold = 120; break;
                case 7: profile.adaptive_max_multiplier = 1; break;
                case 8: profile.adaptive_fractional_real_frame_priority =
                    ls::AdaptiveFractionalRealFramePriority::High; break;
            }
            expect(cap(profile, accepted) == 0.0,
                "Explicit caps, Steady, Recovery and inactive generation must retain their existing pacing");
        }

        SmoothCadencePacerHandoff handoff;
        const SmoothCadencePacerHandoff::TimePoint now{};
        expect(handoff.update(now, 1).active,
            "Precondition failed: an existing FIFO handoff did not activate");
        expect(!handoff.update(now + std::chrono::seconds{1},
                std::nullopt, true).active &&
                handoff.update(now + std::chrono::seconds{2}, 1).active,
            "A deliberate handoff pause for Zink source pacing must not create a failure cooldown");
    }

    std::cout << "profile update tests passed\n";
    return 0;
}
