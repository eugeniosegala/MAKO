import type {
  RuntimeApplicationPhase,
  RuntimeContextState,
  RuntimePendingFrameGenerationPolicy,
  RuntimeScalingMethod,
  RuntimeScalingPipeline,
  RuntimeStatusResult,
} from "../api/makoApi";
import {
  LSFG_MODEL_NEXT,
  type FrameGenerationModelChoice,
} from "../config/frameGenerationModelChoice";
import { detectedRefreshHz, partitionedEffectiveRealFps } from "../config/frameGenerationType";
import t from "../i18n/i18n";

export function scalingInactiveReason(
  status: RuntimeStatusResult,
  profileName: string,
): string | null {
  if (!status.success) return null;
  const context = status.contexts.find(
    (candidate) =>
      !candidate.spatial_scaling.activation_supported &&
      candidate.requested.scaling_enabled &&
      candidate.requested.scaling_method !== "native" &&
      (!profileName ||
        candidate.requested.name === profileName ||
        candidate.applied.name === profileName),
  );
  return context
    ? context.spatial_scaling.inactive_reason ||
        "gamescope-wsi-surface-unproven"
    : null;
}

export interface RuntimeScalingUiState {
  hasContext: boolean;
  /** The running game's profile, when the Renderer chose another than the shown one. */
  runningProfileName: string | null;
  phase: RuntimeApplicationPhase;
  frameGenerationActive: boolean;
  frameGenerationEnabled: boolean;
  frameGenerationModel: FrameGenerationModelChoice | null;
  frameGenerationMode: "off" | "fixed" | "partitioned" | "adaptive";
  frameGenerationAdaptiveStyle: "fractional" | "steady" | null;
  frameGenerationTargetFps: number | null;
  /** Partitioned's real-frame cap after the applied limits, or null in another mode. */
  frameGenerationRealFps: number | null;
  frameGenerationMultiplier: number | null;
  frameGenerationPending: boolean;
  /** A multiplier that waits for room in the game's swapchain, usually until a restart. */
  frameGenerationPolicyPending: RuntimePendingFrameGenerationPolicy | null;
  frameGenerationUnavailableReason: string | null;
  gpuHeadroomState: string;
  gpuHeadroomPercent: number;
  /** The display refresh the running game's Renderer fills, or null when none reports one. */
  displayRefreshHz: number | null;
  partitionedOutputLimitFps: number | null;
  scalingActive: boolean;
  scalingEnabled: boolean;
  scalingActivationSupported: boolean | null;
  scalingPending: boolean;
  inactiveReason: string | null;
  constraintReason: string | null;
  requestedFactor: number;
  nonSupersamplingFactorCeiling: number | null;
  sourceWidth: number;
  sourceHeight: number;
  presentationWidth: number;
  presentationHeight: number;
  gamescopeTargetWidth: number;
  gamescopeTargetHeight: number;
  requestedMethod: RuntimeScalingMethod;
  activeMethod: RuntimeScalingMethod;
  effectiveFactor: number;
  pipeline: RuntimeScalingPipeline;
  supersamplingActive: boolean;
  fallbackReason: string | null;
  /** MAKO Scaler's SMAA stage, and the Renderer's code for why a requested one is not running. */
  antiAliasingActive: boolean;
  antiAliasingInactiveReason: string | null;
}

export const EMPTY_RUNTIME_SCALING_UI_STATE: RuntimeScalingUiState = {
  hasContext: false,
  runningProfileName: null,
  phase: "inactive",
  frameGenerationActive: false,
  frameGenerationEnabled: false,
  frameGenerationUnavailableReason: null,
  frameGenerationModel: null,
  frameGenerationMode: "off",
  frameGenerationAdaptiveStyle: null,
  frameGenerationTargetFps: null,
  frameGenerationRealFps: null,
  frameGenerationMultiplier: null,
  frameGenerationPending: false,
  frameGenerationPolicyPending: null,
  gpuHeadroomState: "off",
  gpuHeadroomPercent: 0,
  displayRefreshHz: null,
  partitionedOutputLimitFps: null,
  scalingActive: false,
  scalingEnabled: false,
  scalingActivationSupported: null,
  scalingPending: false,
  inactiveReason: null,
  constraintReason: null,
  requestedFactor: 1,
  nonSupersamplingFactorCeiling: null,
  sourceWidth: 0,
  sourceHeight: 0,
  presentationWidth: 0,
  presentationHeight: 0,
  gamescopeTargetWidth: 0,
  gamescopeTargetHeight: 0,
  requestedMethod: "native",
  activeMethod: "native",
  effectiveFactor: 1,
  pipeline: "inactive",
  supersamplingActive: false,
  fallbackReason: null,
  antiAliasingActive: false,
  antiAliasingInactiveReason: null,
};

function newestContext(
  contexts: RuntimeContextState[],
  predicate: (context: RuntimeContextState) => boolean,
): RuntimeContextState | undefined {
  return contexts.find(predicate);
}

export function runtimeScalingUiState(
  status: RuntimeStatusResult,
  profileName: string,
): RuntimeScalingUiState {
  if (!status.success) {
    return { ...EMPTY_RUNTIME_SCALING_UI_STATE };
  }
  const matching = status.contexts.filter(
    (candidate) =>
      !profileName ||
      candidate.requested.name === profileName ||
      candidate.applied.name === profileName,
  );
  // Given the running app, the backend also returns its contexts when the
  // Renderer matched the game to another profile. Show what is applied then.
  const contexts = matching.length > 0 ? matching : status.contexts;
  const ceilings = contexts
    .map(
      (candidate) => candidate.spatial_scaling.non_supersampling_factor_ceiling,
    )
    .filter((value): value is number => value !== null && value >= 1);
  const frameContext = newestContext(
    contexts,
    (candidate) => candidate.role === "frame-generation",
  );
  const scalingRequestedContext = newestContext(
    contexts,
    (candidate) => candidate.requested.scaling_enabled,
  );
  const spatialContext =
    // Bridge display-size presentation can have a private spatial graph with
    // Scaling off. Use the applied feature flag, including restart-pending
    // edits, when selecting its user-visible owner.
    newestContext(
      contexts,
      (candidate) =>
        candidate.applied.scaling_enabled && candidate.spatial_scaling.active,
    ) ??
    scalingRequestedContext ??
    newestContext(contexts, (candidate) => candidate.applied.scaling_enabled);
  const appliedFrameProfile = frameContext?.applied;
  const frameGenerationEnabled = Boolean(
    appliedFrameProfile?.frame_generation_enabled,
  );
  // Outside Adaptive, a Partitioned Real FPS marks Partitioned, as the MAKO Overlay reads it.
  const frameGenerationMode = !frameGenerationEnabled
    ? "off"
    : appliedFrameProfile?.adaptive
      ? "adaptive"
      : (appliedFrameProfile?.partitioned_real_fps ?? 0) > 0
        ? "partitioned"
        : "fixed";
  return {
    hasContext: contexts.length > 0,
    runningProfileName:
      matching.length > 0
        ? null
        : ((frameContext ?? contexts[0])?.applied.name ?? null),
    phase: contexts.length > 0 ? status.phase : "inactive",
    frameGenerationActive: Boolean(frameContext?.frame_generation_active),
    frameGenerationEnabled,
    frameGenerationUnavailableReason:
      frameContext?.frame_generation_unavailable?.reason ?? null,
    gpuHeadroomState: frameContext?.gpu_headroom_state ?? "unavailable",
    gpuHeadroomPercent: appliedFrameProfile?.gpu_headroom_percent ?? 0,
    // The frame-generation context may have no feedback while another
    // context for this game already knows the display rate.
    displayRefreshHz:
      detectedRefreshHz(frameContext?.display_refresh_hz) ??
      newestContext(contexts, (c) => detectedRefreshHz(c.display_refresh_hz) !== null)
        ?.display_refresh_hz ?? null,
    // The compositor limit belongs to this swapchain, unlike the display mode.
    partitionedOutputLimitFps: frameGenerationMode === "partitioned"
      ? frameContext?.partitioned_output_limit_fps ?? null
      : null,
    frameGenerationModel: appliedFrameProfile
      ? appliedFrameProfile.frame_generation_model === "mako-fg"
        ? "mako-fg"
        : appliedFrameProfile.lsfg_model === LSFG_MODEL_NEXT
          ? "lsfg-next"
          : appliedFrameProfile.effective_performance_mode
            ? "lsfg-performance"
            : "lsfg-quality"
      : null,
    frameGenerationMode,
    frameGenerationAdaptiveStyle: appliedFrameProfile?.adaptive
      ? appliedFrameProfile.adaptive_auto_base_fps_cap
        ? "steady"
        : "fractional"
      : null,
    frameGenerationTargetFps: appliedFrameProfile?.adaptive
      ? appliedFrameProfile.target_fps
      : null,
    frameGenerationRealFps:
      frameGenerationMode === "partitioned" && appliedFrameProfile
        ? Math.min(
            partitionedEffectiveRealFps(appliedFrameProfile),
            frameContext?.partitioned_output_limit_fps ?? Infinity,
          )
        : null,
    frameGenerationMultiplier: frameGenerationEnabled
      ? appliedFrameProfile?.adaptive
        ? appliedFrameProfile.adaptive_max_multiplier
        : (appliedFrameProfile?.multiplier ?? null)
      : null,
    frameGenerationPending: Boolean(
      frameContext &&
      (frameContext.pending.frame_generation_private ||
        frameContext.pending.process_restart),
    ),
    frameGenerationPolicyPending:
      frameContext?.pending.frame_generation_policy ?? null,
    scalingActive: Boolean(
      spatialContext?.applied.scaling_enabled &&
      spatialContext.spatial_scaling.active,
    ),
    scalingEnabled: Boolean(scalingRequestedContext?.requested.scaling_enabled),
    scalingActivationSupported: spatialContext
      ? spatialContext.spatial_scaling.activation_supported
      : null,
    scalingPending: Boolean(
      spatialContext &&
      (spatialContext.pending.spatial_private ||
        spatialContext.pending.swapchain_recreation ||
        spatialContext.pending.process_restart),
    ),
    inactiveReason:
      spatialContext?.spatial_scaling.inactive_reason ??
      scalingInactiveReason(status, matching.length > 0 ? profileName : ""),
    constraintReason: spatialContext?.spatial_scaling.constraint_reason ?? null,
    requestedFactor:
      spatialContext?.requested.scaling_factor ??
      scalingRequestedContext?.requested.scaling_factor ??
      1,
    nonSupersamplingFactorCeiling:
      ceilings.length > 0 ? Math.min(...ceilings) : null,
    sourceWidth: spatialContext?.spatial_scaling.source_width ?? 0,
    sourceHeight: spatialContext?.spatial_scaling.source_height ?? 0,
    presentationWidth: spatialContext?.spatial_scaling.presentation_width ?? 0,
    presentationHeight:
      spatialContext?.spatial_scaling.presentation_height ?? 0,
    gamescopeTargetWidth:
      spatialContext?.spatial_scaling.gamescope_target_width ?? 0,
    gamescopeTargetHeight:
      spatialContext?.spatial_scaling.gamescope_target_height ?? 0,
    requestedMethod:
      spatialContext?.spatial_scaling.requested_method ?? "native",
    activeMethod: spatialContext?.spatial_scaling.active_method ?? "native",
    effectiveFactor: spatialContext?.spatial_scaling.effective_factor ?? 1,
    pipeline: spatialContext?.spatial_scaling.pipeline ?? "inactive",
    supersamplingActive: Boolean(
      spatialContext?.spatial_scaling.supersampling_active,
    ),
    fallbackReason: spatialContext?.spatial_scaling.fallback_reason ?? null,
    antiAliasingActive: Boolean(
      spatialContext?.spatial_scaling.anti_aliasing_active,
    ),
    antiAliasingInactiveReason:
      spatialContext?.spatial_scaling.anti_aliasing_inactive_reason ?? null,
  };
}

/** Explain why generated frames cannot reach the visible window. */
export function frameGenerationUnavailableMessage(
  reason: RuntimeScalingUiState["frameGenerationUnavailableReason"],
): string | null {
  return reason === "offscreen-x11-window"
    ? t(
        "LIVE_STATUS_FG_OFFSCREEN",
        "Unavailable: the game renders offscreen, so generated frames cannot reach the screen. Try another Proton version or window mode.",
      )
    : null;
}
