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

// Partitioned's Real FPS slider stops at the Renderer's lowest pacing floor; zero is Fixed.
export const PARTITIONED_REAL_FPS_MIN = 10;

// The worked splits the Partitioned description shows: common desktop and handheld refresh rates.
export const PARTITIONED_EXAMPLE_REFRESH_RATES = [120, 90] as const;

export function frameGenerationType(
  config: Pick<ConfigurationData, "adaptive" | "partitioned_real_fps">,
): FrameGenerationType {
  if (config.adaptive) return "fractional";
  return (config.partitioned_real_fps ?? 0) > 0 ? "partitioned" : "fixed";
}

// Partitioned starts from the even split at 120 Hz, the real FPS Fixed would pace to.
export function partitionedDefaultRealFps(multiplier: number): number {
  return Math.round(120 / Math.min(Math.max(multiplier, 2), 5));
}

export function frameGenerationTypeChanges(
  type: FrameGenerationType,
  config: Pick<ConfigurationData, "partitioned_real_fps" | "multiplier">,
): Partial<ConfigurationData> {
  switch (type) {
    case "fixed":
      return { adaptive: false, partitioned_real_fps: 0 };
    case "partitioned":
      return {
        adaptive: false,
        partitioned_real_fps:
          (config.partitioned_real_fps ?? 0) > 0
            ? config.partitioned_real_fps
            : partitionedDefaultRealFps(config.multiplier ?? 2),
        dynamic_cadence_recovery: false,
      };
    case "fractional":
      // The Fractional Adaptive preset: Adaptive without Steady Base Cap.
      return {
        adaptive: true,
        adaptive_auto_base_fps_cap: false,
        dynamic_cadence_recovery: false,
      };
  }
}

export function partitionedRealFpsChanges(
  value: number,
): Partial<ConfigurationData> {
  return { partitioned_real_fps: value, dynamic_cadence_recovery: false };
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
  refresh: number;
  real: number;
  generated: number;
  ratio: string;
}

// What a Partitioned profile delivers at one refresh rate: the real FPS, and generated frames up to the refresh rate
// but never more than the multiplier allows.
export function partitionedSplit(
  realFps: number,
  multiplier: number,
  refresh: number,
): PartitionedSplit {
  const real = Math.min(realFps, refresh);
  const output = Math.min(real * multiplier, refresh);
  const ratio = real > 0 ? output / real : 0;
  return {
    refresh,
    real,
    generated: Math.max(0, output - real),
    ratio: Number.isInteger(ratio) ? ratio.toFixed(0) : ratio.toFixed(1),
  };
}
