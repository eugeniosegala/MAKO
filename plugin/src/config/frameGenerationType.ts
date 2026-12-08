import type { ConfigurationData } from "./configSchema";

// Frame Generation Type: Fixed multiplies every real frame. Partitioned keeps its own Real FPS and generates the rest
// up to the display refresh rate, at most the multiplier. Fractional is Adaptive Frame Generation; profiles that used
// whole-number Adaptive open here too. The Game FPS Limit is separate and applies in every type; with Partitioned,
// the lower of the two applies.
export type FrameGenerationType = "fixed" | "partitioned" | "fractional";
export const FRAME_GENERATION_TYPES: readonly FrameGenerationType[] = [
  "fixed",
  "partitioned",
  "fractional",
];

// Decky knows no display refresh rate. A multiplier chosen for 120 Hz still fills the Steam Deck's 90 Hz screen and
// most TVs; the split it shows says it is for 120 Hz.
export const PARTITIONED_REFRESH_HZ = 120;

export function frameGenerationType(
  config: Pick<ConfigurationData, "adaptive" | "partitioned_real_fps">,
): FrameGenerationType {
  if (config.adaptive) return "fractional";
  return (config.partitioned_real_fps ?? 0) > 0 ? "partitioned" : "fixed";
}

// Partitioned starts from the even split at 120 Hz, the real FPS Fixed would pace to.
export function partitionedDefaultRealFps(multiplier: number): number {
  return Math.round(
    PARTITIONED_REFRESH_HZ / Math.min(Math.max(multiplier, 2), 5),
  );
}

// The smallest multiplier that fills the display at this real FPS. The Renderer generates only what fits, so it is
// a ceiling: it matters only when the game falls short of its real FPS.
export function partitionedMultiplier(realFps: number, refresh: number): number {
  return Math.min(
    5,
    Math.max(2, Math.ceil(refresh / Math.max(realFps, 1) - 1e-9)),
  );
}

// The slider runs from the real FPS 5x fills up to the refresh rate, whose end pauses generation.
export function partitionedRealFpsMinimum(refresh: number): number {
  return Math.ceil(refresh / 5);
}

export function frameGenerationTypeChanges(
  type: FrameGenerationType,
  config: Pick<ConfigurationData, "partitioned_real_fps" | "multiplier">,
): Partial<ConfigurationData> {
  switch (type) {
    case "fixed":
      return { adaptive: false, partitioned_real_fps: 0 };
    case "partitioned": {
      const realFps =
        (config.partitioned_real_fps ?? 0) > 0
          ? config.partitioned_real_fps
          : partitionedDefaultRealFps(config.multiplier ?? 2);
      return {
        adaptive: false,
        partitioned_real_fps: realFps,
        multiplier: partitionedMultiplier(realFps, PARTITIONED_REFRESH_HZ),
        dynamic_cadence_recovery: false,
      };
    }
    case "fractional":
      // The Fractional Adaptive preset: Adaptive without Steady Base Cap.
      return {
        adaptive: true,
        adaptive_auto_base_fps_cap: false,
        dynamic_cadence_recovery: false,
      };
  }
}

// One slider sets the split: its real FPS and the smallest multiplier that fills the display, or at the refresh rate
// pauses generation live, as 0x does elsewhere.
export function partitionedSliderChanges(
  value: number,
  refresh: number,
): Partial<ConfigurationData> {
  if (value >= refresh) return { frame_generation_enabled: false };
  const realFps = Math.max(value, partitionedRealFpsMinimum(refresh));
  return {
    frame_generation_enabled: true,
    partitioned_real_fps: realFps,
    multiplier: partitionedMultiplier(realFps, refresh),
    dynamic_cadence_recovery: false,
  };
}

// The real FPS a Partitioned profile runs at most: the lower of its Real FPS and a set Game FPS Limit.
export function partitionedEffectiveRealFps(
  config: Pick<ConfigurationData, "partitioned_real_fps" | "base_fps_cap">,
): number {
  const partitioned = config.partitioned_real_fps ?? 0;
  const limit = config.base_fps_cap ?? 0;
  return limit > 0 && limit < partitioned ? limit : partitioned;
}

export interface PartitionedSplit {
  real: number;
  generated: number;
  multiplier: number;
}

// What a Partitioned profile delivers at one refresh rate: the real FPS, and generated frames up to the refresh rate
// but never more than the multiplier allows.
export function partitionedSplit(
  realFps: number,
  multiplier: number,
  refresh: number,
): PartitionedSplit {
  const real = Math.min(realFps, refresh);
  return {
    real,
    generated: Math.max(0, Math.min(real * multiplier, refresh) - real),
    multiplier,
  };
}
