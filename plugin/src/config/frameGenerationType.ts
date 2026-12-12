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

// Keep the slider usable when neither the Renderer nor Steam can report the display mode.
export const PARTITIONED_REFRESH_HZ = 120;

export function detectedRefreshHz(value: unknown): number | null {
  return typeof value === "number" && value >= 2 && value <= 1000
    ? Math.round(value)
    : null;
}

export function partitionedRefreshHz(displayRefreshHz?: number | null): number {
  return detectedRefreshHz(displayRefreshHz) ?? PARTITIONED_REFRESH_HZ;
}

// Steam caps the combined output. MAKO's base_fps_cap only limits the real
// part of the split and must never turn a 120 Hz display into a 90 FPS target.
export function partitionedOutputFps(
  refreshHz: number,
  steamLimitFps?: number | null,
): number {
  return steamLimitFps != null && Number.isInteger(steamLimitFps) &&
    steamLimitFps > 0 && steamLimitFps < refreshHz
    ? steamLimitFps
    : refreshHz;
}

export function frameGenerationType(
  config: Pick<ConfigurationData, "adaptive" | "partitioned_real_fps">,
): FrameGenerationType {
  if (config.adaptive) return "adaptive";
  return (config.partitioned_real_fps ?? 0) > 0 ? "partitioned" : "fixed";
}

// Partitioned's slider moves Real FPS one FPS at a time.
export const PARTITIONED_REAL_FPS_STEP = 1;

// A new split starts at half the available output, rounded to a whole real frame.
export function partitionedDefaultRealFps(outputFps: number): number {
  return Math.round(outputFps / (2 * PARTITIONED_REAL_FPS_STEP)) * PARTITIONED_REAL_FPS_STEP;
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

// The slider's first stop: the lowest real FPS that 5x still fills.
export function partitionedSliderMinimum(refresh: number): number {
  const minimum = partitionedRealFpsMinimum(refresh);
  const stepped =
    Math.ceil(minimum / PARTITIONED_REAL_FPS_STEP) * PARTITIONED_REAL_FPS_STEP;
  return stepped < refresh ? stepped : minimum;
}

// The output target is the pause stop. A lower Game FPS Limit ends the
// real-frame steps earlier, immediately before that stop.
export function partitionedSliderStops(outputFps: number, limit = 0): number[] {
  const stops: number[] = [];
  const last = partitionedRealFpsMaximum(outputFps, limit);
  for (
    let fps = partitionedSliderMinimum(outputFps);
    fps <= last;
    fps += PARTITIONED_REAL_FPS_STEP
  ) {
    stops.push(fps);
  }
  stops.push(outputFps);
  return stops;
}

// A saved real rate can exceed the current Steam limit. One step left from
// the end of the slider must immediately make room for a generated frame.
export function partitionedSliderPosition(
  fps: number,
  outputFps: number,
  limit = 0,
): number {
  const stops = partitionedSliderStops(outputFps, limit);
  if (fps >= outputFps) return stops.length - 1;
  let nearest = 0;
  for (let index = 1; index < stops.length - 1; index += 1) {
    if (Math.abs(stops[index] - fps) < Math.abs(stops[nearest] - fps)) {
      nearest = index;
    }
  }
  return nearest;
}

// The starting split follows Steam's output limit. Reserve enough generation
// for the display so lifting a temporary limit needs no profile rewrite.
export function frameGenerationTypeChanges(
  type: FrameGenerationType,
  config: Pick<
    ConfigurationData,
    "partitioned_real_fps" | "multiplier" | "base_fps_cap"
  >,
  refresh: number = PARTITIONED_REFRESH_HZ,
  outputFps: number = refresh,
): Partial<ConfigurationData> {
  switch (type) {
    case "fixed":
      return { adaptive: false, partitioned_real_fps: 0 };
    case "partitioned": {
      const realFps =
        (config.partitioned_real_fps ?? 0) > 0
          ? config.partitioned_real_fps
          : partitionedDefaultRealFps(outputFps);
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

// The highest real FPS the slider sets: one below the refresh rate, and no higher than a set Game FPS Limit, which caps
// real frames in every type. A limit of 47 stops the slider at 47.
export function partitionedRealFpsMaximum(refresh: number, limit = 0): number {
  const top = limit > 0 ? Math.min(limit, refresh - 1) : refresh - 1;
  return Math.max(
    Math.floor(top / PARTITIONED_REAL_FPS_STEP) * PARTITIONED_REAL_FPS_STEP,
    partitionedSliderMinimum(refresh),
  );
}

// The slider edits the limited split but keeps the same display-sized
// multiplier ceiling as a Game FPS Limit edit. The last stop is live pause.
export function partitionedSliderChanges(
  value: number,
  refresh: number,
  limit = 0,
  outputFps = refresh,
): Partial<ConfigurationData> {
  if (value >= outputFps) return { frame_generation_enabled: false };
  const realFps = Math.min(
    Math.max(
      Math.round(value / PARTITIONED_REAL_FPS_STEP) * PARTITIONED_REAL_FPS_STEP,
      partitionedSliderMinimum(outputFps),
    ),
    partitionedRealFpsMaximum(outputFps, limit),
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

// The output cap applies to the sum. Real frames take priority.
export function partitionedSplit(
  realFps: number,
  multiplier: number,
  outputFps: number,
): PartitionedSplit {
  const real = Math.min(realFps, outputFps);
  return {
    real,
    generated: Math.max(0, Math.min(real * multiplier, outputFps) - real),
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
  if (Number.isInteger(ratio)) return ratio.toFixed(0);
  // Keep the exact 2x stop distinguishable from the whole FPS on either side.
  const rounded = ratio.toFixed(1);
  return rounded.endsWith(".0") ? ratio.toFixed(2) : rounded;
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
