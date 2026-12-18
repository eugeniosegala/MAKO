import { describe, expect, test } from "vitest";
import type {
  RuntimeContextState,
  RuntimeStatusResult,
} from "../../src/api/makoApi";
import {
  runtimeScalingUiState,
  scalingInactiveReason,
} from "../../src/utils/runtimeScalingUtils";

const context = {
  role: "frame-generation",
  frame_generation_active: true,
  pending: {
    frame_generation_private: false,
    spatial_private: false,
    swapchain_recreation: false,
    process_restart: false,
  },
  requested: {
    name: "game",
    scaling_enabled: true,
    scaling_method: "ls1",
    scaling_factor: 2,
  },
  applied: {
    name: "game",
    frame_generation_enabled: true,
    adaptive: true,
    target_fps: 120,
    adaptive_max_multiplier: 3,
    multiplier: 2,
    scaling_enabled: true,
  },
  spatial_scaling: {
    active: false,
    activation_supported: false,
    inactive_reason: "gamescope-wsi-surface-unproven",
    constraint_reason: null,
    source_width: 960,
    source_height: 540,
    presentation_width: 1280,
    presentation_height: 720,
    gamescope_target_width: 1280,
    gamescope_target_height: 800,
    requested_method: "ls1",
    active_method: "native",
    effective_factor: 4 / 3,
    pipeline: "inactive",
    supersampling_active: false,
    fallback_reason: null,
    non_supersampling_factor_ceiling: 4 / 3,
  },
} as RuntimeContextState;

const status = (contexts: RuntimeContextState[]): RuntimeStatusResult => ({
  success: true,
  phase: "active",
  contexts,
  message: "",
  error: null,
});

describe("runtime scaling availability", () => {
  test("only takes the Partitioned limit from the running frame-generation context", () => {
    const fg = {
      ...context,
      display_refresh_hz: 90,
      partitioned_output_limit_fps: 45,
      applied: { ...context.applied, adaptive: false, partitioned_real_fps: 30 },
    };
    const spatial = { ...fg, role: "spatial-scaling" as const, partitioned_output_limit_fps: 20 };
    expect(runtimeScalingUiState(status([fg, spatial]), "game")).toMatchObject({
      partitionedOutputLimitFps: 45, displayRefreshHz: 90, frameGenerationRealFps: 30,
    });
    const capped = { ...fg, applied: { ...fg.applied, partitioned_real_fps: 60, base_fps_cap: 50 } };
    expect(runtimeScalingUiState(status([capped]), "game").frameGenerationRealFps).toBe(45);
    expect(runtimeScalingUiState(status([{ ...capped, partitioned_output_limit_fps: null }]), "game")
      .frameGenerationRealFps).toBe(50);
    expect(runtimeScalingUiState(status([context, spatial]), "game").partitionedOutputLimitFps).toBeNull();
  });

  test("uses the game's other refresh reading when frame generation has none", () => {
    const spatial = { ...context, role: "spatial-scaling" as const, display_refresh_hz: 90 };
    for (const display_refresh_hz of [null, 0, 1, 1001]) {
      const result = status([{ ...context, display_refresh_hz }, spatial]);
      expect(runtimeScalingUiState(result, "game").displayRefreshHz).toBe(90);
    }
    const result = status([spatial, { ...context, display_refresh_hz: 60 }]);
    expect(runtimeScalingUiState(result, "game").displayRefreshHz).toBe(60);
    expect(runtimeScalingUiState(status([context]), "game").displayRefreshHz).toBeNull();
  });

  const hdrResizeContext = {
    ...context,
    requested: { ...context.requested, scaling_enabled: false },
    applied: { ...context.applied, scaling_enabled: false },
    pending: { ...context.pending, spatial_private: true },
    spatial_scaling: {
      ...context.spatial_scaling,
      active: true,
      activation_supported: true,
      inactive_reason: null,
      source_width: 2560,
      source_height: 1440,
      presentation_width: 3840,
      presentation_height: 2160,
      active_method: "native",
      effective_factor: 1.5,
      pipeline: "post-frame-generation",
    },
  } as RuntimeContextState;

  test("keeps Scaling off across HDR window replacements with internal resize telemetry", () => {
    for (const sourceWidth of [2560, 3840, 2560]) {
      const resized = {
        ...hdrResizeContext,
        spatial_scaling: {
          ...hdrResizeContext.spatial_scaling,
          source_width: sourceWidth,
          active: sourceWidth !== 3840,
        },
      };
      expect(runtimeScalingUiState(status([resized]), "game")).toMatchObject({
        hasContext: true,
        frameGenerationActive: true,
        scalingActive: false,
        scalingEnabled: false,
        scalingPending: false,
        inactiveReason: null,
        fallbackReason: null,
      });
    }
  });

  test("keeps applied Scaling active until a requested disable takes effect", () => {
    const pendingDisable = {
      ...hdrResizeContext,
      applied: { ...context.applied, scaling_enabled: true },
      pending: { ...context.pending, process_restart: true },
    };
    expect(
      runtimeScalingUiState(status([pendingDisable]), "game"),
    ).toMatchObject({
      scalingActive: true,
      scalingEnabled: false,
      scalingPending: true,
      sourceWidth: 2560,
      presentationWidth: 3840,
    });
  });

  test("does not count HDR resize as Scaling while enable waits for restart", () => {
    const pendingEnable = {
      ...hdrResizeContext,
      requested: { ...context.requested, scaling_enabled: true },
      pending: { ...context.pending, process_restart: true },
    };
    expect(
      runtimeScalingUiState(status([pendingEnable]), "game"),
    ).toMatchObject({
      scalingActive: false,
      scalingEnabled: true,
      scalingPending: true,
    });
  });

  test("selects the user scaling owner ahead of an internal HDR resize", () => {
    const userScaling = {
      ...context,
      role: "spatial-scaling",
      spatial_scaling: {
        ...context.spatial_scaling,
        active: true,
        activation_supported: true,
        inactive_reason: null,
        active_method: "mako",
        pipeline: "pre-frame-generation",
      },
    } as RuntimeContextState;
    expect(
      runtimeScalingUiState(status([hdrResizeContext, userScaling]), "game"),
    ).toMatchObject({
      scalingActive: true,
      sourceWidth: 960,
      presentationWidth: 1280,
      activeMethod: "mako",
      pipeline: "pre-frame-generation",
    });
  });

  test("live status reports the applied display target instead of the saved fallback", () => {
    const automatic = {
      ...context,
      requested: {
        ...context.requested,
        adaptive_target_refresh_rate: true,
        target_fps: 90,
      },
      applied: {
        ...context.applied,
        adaptive_target_refresh_rate: true,
        target_fps: 60,
      },
    } as RuntimeContextState;
    expect(
      runtimeScalingUiState(status([automatic]), "game")
        .frameGenerationTargetFps,
    ).toBe(60);
  });

  test("exposes an unproven Gamescope WSI surface for the active profile", () => {
    expect(scalingInactiveReason(status([context]), "game")).toBe(
      "gamescope-wsi-surface-unproven",
    );
  });

  test("does not warn for another profile or native resolution", () => {
    expect(scalingInactiveReason(status([context]), "other")).toBeNull();
    expect(
      scalingInactiveReason(
        status([
          {
            ...context,
            requested: { ...context.requested, scaling_method: "native" },
          },
        ]),
        "game",
      ),
    ).toBeNull();
  });

  test("shows the running game's context when the Renderer chose another profile", () => {
    const running = runtimeScalingUiState(status([context]), "mako");
    expect(running).toMatchObject({
      hasContext: true,
      runningProfileName: "game",
      frameGenerationActive: true,
      frameGenerationMode: "adaptive",
      inactiveReason: "gamescope-wsi-surface-unproven",
    });
    expect(
      runtimeScalingUiState(status([context]), "game").runningProfileName,
    ).toBeNull();
    expect(runtimeScalingUiState(status([]), "mako")).toMatchObject({
      hasContext: false,
      runningProfileName: null,
    });
  });

  test("uses the safest renderer-proven live factor ceiling", () => {
    const second = {
      ...context,
      context: 2,
      spatial_scaling: {
        ...context.spatial_scaling,
        non_supersampling_factor_ceiling: 1.5,
      },
    } as RuntimeContextState;
    expect(
      runtimeScalingUiState(status([second, context]), "game"),
    ).toMatchObject({
      hasContext: true,
      frameGenerationActive: true,
      frameGenerationMode: "adaptive",
      frameGenerationAdaptiveStyle: "fractional",
      frameGenerationTargetFps: 120,
      frameGenerationMultiplier: 3,
      scalingActivationSupported: false,
      inactiveReason: "gamescope-wsi-surface-unproven",
      nonSupersamplingFactorCeiling: 4 / 3,
    });
  });

  test("uses the active scaling owner for authoritative extents and method", () => {
    const scalingContext = {
      ...context,
      role: "spatial-scaling",
      context: 3,
      frame_generation_active: false,
      spatial_scaling: {
        ...context.spatial_scaling,
        active: true,
        activation_supported: true,
        inactive_reason: null,
        constraint_reason: "variable-surface-memory-budget",
        presentation_width: 1440,
        presentation_height: 810,
        requested_method: "ls1",
        active_method: "mako",
        effective_factor: 1.5,
        pipeline: "pre-frame-generation",
        supersampling_active: true,
        fallback_reason: "translator unavailable",
      },
    } as RuntimeContextState;

    expect(
      runtimeScalingUiState(status([scalingContext, context]), "game"),
    ).toMatchObject({
      scalingActive: true,
      scalingActivationSupported: true,
      sourceWidth: 960,
      sourceHeight: 540,
      presentationWidth: 1440,
      presentationHeight: 810,
      requestedMethod: "ls1",
      activeMethod: "mako",
      effectiveFactor: 1.5,
      requestedFactor: 2,
      constraintReason: "variable-surface-memory-budget",
      pipeline: "pre-frame-generation",
      supersamplingActive: true,
      fallbackReason: "translator unavailable",
    });
  });

  test("surfaces an inactive memory limit without treating the surface as unsupported", () => {
    const memoryLimitedContext = {
      ...context,
      spatial_scaling: {
        ...context.spatial_scaling,
        activation_supported: true,
        inactive_reason: "variable-surface-memory-budget",
      },
    } as RuntimeContextState;

    expect(
      scalingInactiveReason(status([memoryLimitedContext]), "game"),
    ).toBeNull();
    expect(
      runtimeScalingUiState(status([memoryLimitedContext]), "game"),
    ).toMatchObject({
      scalingActive: false,
      scalingActivationSupported: true,
      inactiveReason: "variable-surface-memory-budget",
    });

    const allocationFreeLowerContext = {
      ...context,
      role: "spatial-scaling",
      context: 4,
      frame_generation_active: false,
      requested: {
        ...context.requested,
        scaling_enabled: false,
        scaling_method: "native",
      },
      applied: {
        ...context.applied,
        scaling_enabled: false,
      },
      spatial_scaling: {
        ...context.spatial_scaling,
        active: false,
        activation_supported: true,
        inactive_reason: null,
      },
    } as RuntimeContextState;
    expect(
      runtimeScalingUiState(
        status([allocationFreeLowerContext, memoryLimitedContext]),
        "game",
      ),
    ).toMatchObject({
      scalingActive: false,
      scalingEnabled: true,
      scalingActivationSupported: true,
      requestedFactor: 2,
      inactiveReason: "variable-surface-memory-budget",
    });
  });

  test("names a multiplier that waits for room in the game's swapchain", () => {
    const waiting = {
      ...context,
      pending: {
        ...context.pending,
        swapchain_recreation: true,
        frame_generation_policy: {
          adaptive: false,
          multiplier: 5,
          partitioned_real_fps: 0,
        },
      },
      applied: { ...context.applied, adaptive: false, multiplier: 4 },
    };
    expect(runtimeScalingUiState(status([waiting]), "game")).toMatchObject({
      frameGenerationMode: "fixed",
      frameGenerationRealFps: null,
      frameGenerationMultiplier: 4,
      frameGenerationPending: false,
      frameGenerationPolicyPending: {
        adaptive: false,
        multiplier: 5,
        partitioned_real_fps: 0,
      },
    });
    // Renderers before 5.8.0 publish no waiting policy.
    expect(
      runtimeScalingUiState(status([context]), "game")
        .frameGenerationPolicyPending,
    ).toBeNull();
  });

  test("reports a running Partitioned split, not Fixed", () => {
    const partitioned = {
      ...context,
      applied: {
        ...context.applied,
        adaptive: false,
        frame_generation_enabled: true,
        partitioned_real_fps: 50,
        multiplier: 3,
      },
    };
    expect(runtimeScalingUiState(status([partitioned]), "game")).toMatchObject({
      frameGenerationMode: "partitioned",
      frameGenerationRealFps: 50,
      frameGenerationMultiplier: 3,
    });
    // Adaptive keeps any saved Real FPS but does not apply it.
    expect(
      runtimeScalingUiState(
        status([
          {
            ...partitioned,
            applied: { ...partitioned.applied, adaptive: true },
          },
        ]),
        "game",
      ),
    ).toMatchObject({
      frameGenerationMode: "adaptive",
      frameGenerationRealFps: null,
    });
  });

  test("reports Steady Adaptive from the applied automatic base cap", () => {
    expect(
      runtimeScalingUiState(
        status([
          {
            ...context,
            applied: {
              ...context.applied,
              adaptive_auto_base_fps_cap: true,
            },
          },
        ]),
        "game",
      ),
    ).toMatchObject({ frameGenerationAdaptiveStyle: "steady" });
  });

  test.each([
    [{ frame_generation_model: "mako-fg", effective_performance_mode: true }, "mako-fg"],
    [{ frame_generation_model: "lossless-scaling", effective_performance_mode: false }, "lsfg-quality"],
    [{ frame_generation_model: "lossless-scaling", effective_performance_mode: true }, "lsfg-performance"],
    [{ frame_generation_model: "lossless-scaling", lsfg_model: "lsfg-3.1", effective_performance_mode: true }, "lsfg-performance"],
    [{ frame_generation_model: "lossless-scaling", lsfg_model: "lsfg-next", effective_performance_mode: true }, "lsfg-next"],
    // Unavailable LSFG Next runs MAKO FG instead.
    [{ frame_generation_model: "mako-fg", lsfg_model: "lsfg-next", effective_performance_mode: false }, "mako-fg"],
  ])("names the applied model like the picker: %o", (applied, model) => {
    expect(
      runtimeScalingUiState(
        status([{ ...context, applied: { ...context.applied, ...applied } }]),
        "game",
      ),
    ).toMatchObject({ frameGenerationModel: model });
  });
});
