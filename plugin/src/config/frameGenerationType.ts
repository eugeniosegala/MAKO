import type { ConfigurationData } from "./configSchema";
import { baseFpsCapChanges } from "./fractionalAdaptivePreset";

// Frame Generation Type: Fixed multiplies every real frame. Partitioned keeps its own Real FPS and generates the rest
// up to the display refresh rate, at most the multiplier. Adaptive targets an output FPS, Steady by default, with
// Fractional Adaptive inside it. The Game FPS Limit is separate and applies in every type; with Partitioned, the lower
// of the two applies.
export type FrameGenerationType = "fixed" | "partitioned" | "adaptive";
// Dropdown order: Fixed, Adaptive, then Partitioned.
export const FRAME_GENERATION_TYPES: readonly FrameGenerationType[] = [
  "fixed",
  "adaptive",
  "partitioned",
];

// The running game's Renderer reports the display refresh it fills. Until one does, Partitioned works its split out
// for 120 Hz and says so.
export const PARTITIONED_REFRESH_HZ = 120;

export function partitionedRefreshHz(displayRefreshHz?: number | null): number {
  return displayRefreshHz && displayRefreshHz > 1 && displayRefreshHz <= 1000
    ? Math.round(displayRefreshHz)
    : PARTITIONED_REFRESH_HZ;
}

export function frameGenerationType(
  config: Pick<ConfigurationData, "adaptive" | "partitioned_real_fps">,
): FrameGenerationType {
  if (config.adaptive) return "adaptive";
  return (config.partitioned_real_fps ?? 0) > 0 ? "partitioned" : "fixed";
}

// Partitioned's slider moves Real FPS in steps of 5, so splits stay even: 45 or 50 real rather than 47.
export const PARTITIONED_REAL_FPS_STEP = 5;

// Partitioned starts near half the refresh rate, the even 2x split, on a step of 5, and the player moves it from
// there.
export function partitionedDefaultRealFps(refresh: number): number {
  return Math.round(refresh / (2 * PARTITIONED_REAL_FPS_STEP)) * PARTITIONED_REAL_FPS_STEP;
}

// The smallest multiplier that fills the display at this real FPS. The Renderer generates only what fits, so it is
// a ceiling: it matters only when the game falls short of its real FPS.
export function partitionedMultiplier(realFps: number, refresh: number): number {
  return Math.min(
    5,
    Math.max(2, Math.ceil(refresh / Math.max(realFps, 1) - 1e-9)),
  );
}

// The lowest real FPS 5x fills. The Renderer applies no floor: a lower Game FPS Limit runs below it at 5x and leaves
// part of the refresh rate unfilled.
export function partitionedRealFpsMinimum(refresh: number): number {
  return Math.ceil(refresh / 5);
}

// The slider's first stop: the lowest step of 5 that 5x still fills.
export function partitionedSliderMinimum(refresh: number): number {
  const minimum = partitionedRealFpsMinimum(refresh);
  const stepped =
    Math.ceil(minimum / PARTITIONED_REAL_FPS_STEP) * PARTITIONED_REAL_FPS_STEP;
  return stepped < refresh ? stepped : minimum;
}

// The slider's stops in order: every step of 5 from the first stop to the last below the refresh rate, then the
// refresh rate itself, which pauses generation. A refresh rate that is not a step of 5, such as 47 Hz, keeps its own
// pause stop: 10 to 45, then 47. A set Game FPS Limit ends the steps at its own stop, so the next stop pauses: 25 to
// 45, then 120 for a limit of 47.
export function partitionedSliderStops(refresh: number, limit = 0): number[] {
  const stops: number[] = [];
  const last = partitionedRealFpsMaximum(refresh, limit);
  for (
    let fps = partitionedSliderMinimum(refresh);
    fps <= last;
    fps += PARTITIONED_REAL_FPS_STEP
  ) {
    stops.push(fps);
  }
  stops.push(refresh);
  return stops;
}

// Where the handle sits for a real FPS: the nearest stop below the pause stop, or the pause stop at the refresh rate.
export function partitionedSliderPosition(
  fps: number,
  refresh: number,
  limit = 0,
): number {
  const stops = partitionedSliderStops(refresh, limit);
  if (fps >= refresh) return stops.length - 1;
  let nearest = 0;
  for (let index = 1; index < stops.length - 1; index += 1) {
    if (Math.abs(stops[index] - fps) < Math.abs(stops[nearest] - fps)) {
      nearest = index;
    }
  }
  return nearest;
}

// Switching to Partitioned picks the smallest multiplier that fills the display at the real FPS that then applies,
// so a lower Game FPS Limit still fills it.
export function frameGenerationTypeChanges(
  type: FrameGenerationType,
  config: Pick<
    ConfigurationData,
    "partitioned_real_fps" | "multiplier" | "base_fps_cap"
  >,
  refresh: number = PARTITIONED_REFRESH_HZ,
): Partial<ConfigurationData> {
  switch (type) {
    case "fixed":
      return { adaptive: false, partitioned_real_fps: 0 };
    case "partitioned": {
      const realFps =
        (config.partitioned_real_fps ?? 0) > 0
          ? config.partitioned_real_fps
          : partitionedDefaultRealFps(refresh);
      const applied = partitionedAppliedRealFps(
        { partitioned_real_fps: realFps, base_fps_cap: config.base_fps_cap },
        refresh,
      );
      return {
        adaptive: false,
        partitioned_real_fps: realFps,
        multiplier: partitionedMultiplier(applied, refresh),
        dynamic_cadence_recovery: false,
      };
    }
    case "adaptive":
      // As the Adaptive switch did: its saved Steady or Fractional choice stays.
      return { adaptive: true };
  }
}

// The highest real FPS the slider sets: the last step of 5 below the refresh rate, and no higher than a set Game FPS
// Limit, which caps real frames in every type. A limit of 47 stops the slider at 45.
export function partitionedRealFpsMaximum(refresh: number, limit = 0): number {
  const top = limit > 0 ? Math.min(limit, refresh - 1) : refresh - 1;
  return Math.max(
    Math.floor(top / PARTITIONED_REAL_FPS_STEP) * PARTITIONED_REAL_FPS_STEP,
    partitionedSliderMinimum(refresh),
  );
}

// One slider sets the split: its real FPS, on the nearest step of 5, and the smallest multiplier that fills the
// display at the real FPS that applies, or at the refresh rate pauses generation live, as 0x does elsewhere.
export function partitionedSliderChanges(
  value: number,
  refresh: number,
  limit = 0,
): Partial<ConfigurationData> {
  if (value >= refresh) return { frame_generation_enabled: false };
  const realFps = Math.min(
    Math.max(
      Math.round(value / PARTITIONED_REAL_FPS_STEP) * PARTITIONED_REAL_FPS_STEP,
      partitionedSliderMinimum(refresh),
    ),
    partitionedRealFpsMaximum(refresh, limit),
  );
  return {
    frame_generation_enabled: true,
    partitioned_real_fps: realFps,
    multiplier: partitionedMultiplier(
      partitionedAppliedRealFps(
        { partitioned_real_fps: realFps, base_fps_cap: limit },
        refresh,
      ),
      refresh,
    ),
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

// The real FPS a Partitioned profile runs at on one display: the lower of its Real FPS and a set Game FPS Limit,
// below the refresh rate. Like the Renderer, it applies no floor.
export function partitionedAppliedRealFps(
  config: Pick<ConfigurationData, "partitioned_real_fps" | "base_fps_cap">,
  refresh: number,
): number {
  return Math.min(partitionedEffectiveRealFps(config), refresh - 1);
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

// How a split's generated frames fall after each real frame: one count per generated slot, the first slot right
// after a real frame. 50 real at 3x on 120 Hz gives [50, 20]: every real frame gets one generated frame and 20 of
// them a second.
export function partitionedSlots(split: PartitionedSplit): number[] {
  const slots: number[] = [];
  for (let slot = 0; slot < split.multiplier - 1; slot += 1) {
    const count = Math.min(split.real, split.generated - slot * split.real);
    if (count <= 0) break;
    slots.push(count);
  }
  return slots;
}

// The output ratio a split delivers, real plus generated over real, such as 2.4 for 50 real at 120 Hz.
export function partitionedRatio(split: PartitionedSplit): string {
  const ratio = split.real > 0 ? (split.real + split.generated) / split.real : 0;
  return Number.isInteger(ratio) ? ratio.toFixed(0) : ratio.toFixed(1);
}

// A Game FPS Limit change in Partitioned re-picks the smallest multiplier that fills the display at the real FPS
// that then applies, so a lower limit still fills it and a higher one steps back down.
export function gameFpsLimitChanges(
  value: number,
  config: Pick<ConfigurationData, "adaptive" | "partitioned_real_fps">,
  refresh: number = PARTITIONED_REFRESH_HZ,
): Partial<ConfigurationData> {
  const changes = baseFpsCapChanges(value);
  if (frameGenerationType(config) !== "partitioned") return changes;
  const applied = partitionedAppliedRealFps(
    { partitioned_real_fps: config.partitioned_real_fps, base_fps_cap: value },
    refresh,
  );
  return { ...changes, multiplier: partitionedMultiplier(applied, refresh) };
}
