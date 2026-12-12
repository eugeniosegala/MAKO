import { describe, expect, test } from "vitest";

import { getDefaults } from "../../src/config/configSchema";
import {
  frameGenerationType,
  frameGenerationTypeChanges,
  partitionedDefaultRealFps,
  gameFpsLimitChanges,
  partitionedAppliedRealFps,
  partitionedEffectiveRealFps,
  partitionedMultiplier,
  partitionedOutputFps,
  partitionedRatio,
  partitionedRealFpsMinimum,
  partitionedRefreshHz,
  partitionedRealFpsMaximum,
  partitionedSliderChanges,
  partitionedSliderMinimum,
  partitionedSliderPosition,
  partitionedSliderStops,
  partitionedSlots,
  partitionedSplit,
} from "../../src/config/frameGenerationType";

describe("Frame Generation Type", () => {
  test("reads the type without the Real FPS Limit", () => {
    const defaults = getDefaults();
    const fixedWithLimit = { ...defaults, adaptive: false, base_fps_cap: 50 };
    expect(frameGenerationType(fixedWithLimit)).toBe("fixed");
    const partitioned = { ...defaults, adaptive: false, partitioned_real_fps: 50 };
    expect(frameGenerationType(partitioned)).toBe("partitioned");
    const fractional = { ...defaults, adaptive: true, partitioned_real_fps: 50 };
    expect(frameGenerationType(fractional)).toBe("adaptive");
    // Steady and Fractional Adaptive both open as Adaptive.
    const steady = { ...defaults, adaptive: true, adaptive_auto_base_fps_cap: true };
    expect(frameGenerationType(steady)).toBe("adaptive");
  });

  test("leaves the Real FPS Limit alone when the type changes", () => {
    const defaults = getDefaults();
    const partitioned = { ...defaults, partitioned_real_fps: 50, base_fps_cap: 45 };
    expect(frameGenerationTypeChanges("fixed", partitioned)).toEqual({
      adaptive: false,
      partitioned_real_fps: 0,
    });
    const fixed = { ...defaults, multiplier: 3, partitioned_real_fps: 0 };
    expect(frameGenerationTypeChanges("partitioned", fixed)).toEqual({
      adaptive: false,
      partitioned_real_fps: 60,
      multiplier: 2,
      dynamic_cadence_recovery: false,
    });
    expect(frameGenerationTypeChanges("partitioned", fixed, 90)).toMatchObject({
      partitioned_real_fps: 45,
      multiplier: 2,
    });
    expect(
      frameGenerationTypeChanges("partitioned", { ...fixed, partitioned_real_fps: 50 })
        .partitioned_real_fps,
    ).toBe(50);
    expect(frameGenerationTypeChanges("adaptive", defaults)).toEqual({ adaptive: true });
    // Switching to Partitioned fills the display at a lower Real FPS Limit, as a limit change does.
    expect(
      frameGenerationTypeChanges("partitioned", {
        ...fixed,
        partitioned_real_fps: 60,
        base_fps_cap: 30,
      }),
    ).toEqual({
      adaptive: false,
      partitioned_real_fps: 60,
      multiplier: 4,
      dynamic_cadence_recovery: false,
    });
    expect(
      frameGenerationTypeChanges("partitioned", { ...fixed, base_fps_cap: 20 })
        .multiplier,
    ).toBe(5);
    expect(partitionedSliderChanges(55, 120)).toEqual({
      frame_generation_enabled: true,
      partitioned_real_fps: 55,
      multiplier: 3,
      dynamic_cadence_recovery: false,
    });
    // The slider moves one FPS at a time, from the lowest real FPS 5x fills to one below the refresh rate.
    expect(partitionedSliderChanges(10, 120).partitioned_real_fps).toBe(24);
    expect(partitionedSliderChanges(47, 120).partitioned_real_fps).toBe(47);
    expect(partitionedSliderChanges(48, 120).partitioned_real_fps).toBe(48);
    expect(partitionedSliderChanges(118, 120).partitioned_real_fps).toBe(118);
    expect(partitionedSliderChanges(46, 47)).toEqual({
      frame_generation_enabled: true,
      partitioned_real_fps: 46,
      multiplier: 2,
      dynamic_cadence_recovery: false,
    });
    expect(partitionedSliderChanges(120, 120)).toEqual({
      frame_generation_enabled: false,
    });
    // A set Real FPS Limit caps the slider's real FPS.
    expect(partitionedSliderChanges(110, 120, 90).partitioned_real_fps).toBe(90);
    expect(partitionedSliderChanges(119, 120, 90).multiplier).toBe(2);
    expect(partitionedSliderChanges(120, 120, 90)).toEqual({
      frame_generation_enabled: false,
    });
    // The slider stops at the limit itself.
    expect(partitionedSliderChanges(60, 120, 47).partitioned_real_fps).toBe(47);
    expect(partitionedRealFpsMaximum(120, 47)).toBe(47);
    // The multiplier fills the display at the real FPS that applies: 17 under a limit of 17.
    expect(partitionedSliderChanges(20, 80, 17)).toEqual({
      frame_generation_enabled: true,
      partitioned_real_fps: 17,
      multiplier: 5,
      dynamic_cadence_recovery: false,
    });
  });

  test("ends the steps at a Real FPS Limit, so the next stop pauses", () => {
    const steps = (from: number, to: number) =>
      Array.from({ length: to - from + 1 }, (_, index) => from + index);
    expect(partitionedSliderStops(120, 47)).toEqual([...steps(24, 47), 120]);
    expect(partitionedSliderStops(120, 90)).toEqual([...steps(24, 90), 120]);
    // A limit below the first stop leaves the first stop and the pause stop.
    expect(partitionedSliderStops(120, 20)).toEqual([24, 120]);
    expect(partitionedSliderStops(120, 200)).toEqual(
      partitionedSliderStops(120),
    );
    expect(partitionedSliderPosition(47, 120, 47)).toBe(23);
    expect(partitionedSliderPosition(20, 120, 20)).toBe(0);
    expect(partitionedSliderPosition(120, 120, 47)).toBe(24);
  });

  test("offers a stop at every real FPS, then the refresh rate that pauses", () => {
    const steps = (from: number, to: number) =>
      Array.from({ length: to - from + 1 }, (_, index) => from + index);
    expect(partitionedSliderStops(120)).toEqual([...steps(24, 119), 120]);
    expect(partitionedSliderStops(90)).toEqual([...steps(18, 89), 90]);
    expect(partitionedSliderStops(144)).toEqual([...steps(29, 143), 144]);
    expect(partitionedSliderStops(47)).toEqual([...steps(10, 46), 47]);
    expect([120, 90, 60, 144, 47].map(partitionedSliderMinimum)).toEqual([24, 18, 12, 29, 10]);
    // The handle takes its own stop, never the pause stop while generation runs.
    expect(partitionedSliderPosition(50, 120)).toBe(26);
    expect(partitionedSliderPosition(47, 120)).toBe(23);
    expect(partitionedSliderPosition(24, 120)).toBe(0);
    expect(partitionedSliderPosition(119, 120)).toBe(95);
    expect(partitionedSliderPosition(120, 120)).toBe(96);
  });

  test("applies the lower of Real FPS and the Real FPS Limit", () => {
    expect(partitionedEffectiveRealFps({ partitioned_real_fps: 60, base_fps_cap: 0 })).toBe(60);
    expect(partitionedEffectiveRealFps({ partitioned_real_fps: 60, base_fps_cap: 45 })).toBe(45);
    expect(partitionedEffectiveRealFps({ partitioned_real_fps: 60, base_fps_cap: 90 })).toBe(60);
    // Like the Renderer, no floor: a limit below what 5x fills applies as it is.
    expect(
      partitionedAppliedRealFps(
        { partitioned_real_fps: 60, base_fps_cap: 20 },
        120,
      ),
    ).toBe(20);
    expect(
      partitionedAppliedRealFps(
        { partitioned_real_fps: 25, base_fps_cap: 0 },
        144,
      ),
    ).toBe(25);
    expect(
      partitionedAppliedRealFps(
        { partitioned_real_fps: 115, base_fps_cap: 0 },
        60,
      ),
    ).toBe(59);
  });

  test("shows the ratio a split delivers", () => {
    expect(partitionedRatio(partitionedSplit(50, 3, 120))).toBe("2.4");
    expect(partitionedRatio(partitionedSplit(60, 2, 120))).toBe("2");
    expect(partitionedRatio(partitionedSplit(45, 2, 120))).toBe("2");
    expect(partitionedRatio(partitionedSplit(45, 3, 120))).toBe("2.7");
  });

  test("re-picks Partitioned's multiplier when the Real FPS Limit changes", () => {
    const partitioned = { adaptive: false, partitioned_real_fps: 60 };
    expect(gameFpsLimitChanges(45, partitioned)).toEqual({
      base_fps_cap: 45,
      dynamic_cadence_recovery: false,
      multiplier: 3,
    });
    expect(gameFpsLimitChanges(0, partitioned).multiplier).toBe(2);
    expect(gameFpsLimitChanges(40, partitioned, 90).multiplier).toBe(3);
    expect(gameFpsLimitChanges(20, partitioned).multiplier).toBe(5);
    expect(gameFpsLimitChanges(45, { adaptive: false, partitioned_real_fps: 0 })).not.toHaveProperty(
      "multiplier",
    );
    expect(gameFpsLimitChanges(45, { adaptive: true, partitioned_real_fps: 60 })).not.toHaveProperty(
      "multiplier",
    );
  });

  test("splits generated frames by their slot after each real frame", () => {
    expect(partitionedSlots(partitionedSplit(50, 3, 120))).toEqual([50, 20]);
    expect(partitionedSlots(partitionedSplit(30, 4, 120))).toEqual([30, 30, 30]);
    expect(partitionedSlots(partitionedSplit(60, 2, 120))).toEqual([60]);
    expect(partitionedSlots(partitionedSplit(45, 3, 120))).toEqual([45, 30]);
    expect(partitionedSlots(partitionedSplit(24, 5, 120))).toEqual([24, 24, 24, 24]);
    expect(partitionedSlots(partitionedSplit(100, 2, 90))).toEqual([]);
  });

  test("starts Partitioned at half the refresh rate, rounded", () => {
    expect([120, 90, 60, 144, 47, 165].map(partitionedDefaultRealFps)).toEqual([
      60, 45, 30, 72, 24, 83,
    ]);
  });

  test("uses the total Steam budget for a new split and keeps the display ceiling for uncapping", () => {
    const fromFixed = { ...getDefaults(), adaptive: false, partitioned_real_fps: 0 };
    const output = partitionedOutputFps(120, 90);
    expect(output).toBe(90);
    expect(frameGenerationTypeChanges("partitioned", fromFixed, 120, output)).toMatchObject({
      partitioned_real_fps: 45,
      multiplier: 3,
    });
    expect(frameGenerationTypeChanges("partitioned", { ...fromFixed, base_fps_cap: 90 }, 120))
      .toMatchObject({ partitioned_real_fps: 60, multiplier: 2 });
    expect(frameGenerationTypeChanges("partitioned", { ...fromFixed, partitioned_real_fps: 60 }, 120, output))
      .toMatchObject({ partitioned_real_fps: 60, multiplier: 2 });
    expect(partitionedSliderChanges(18, 120, 0, output))
      .toMatchObject({ partitioned_real_fps: 18, multiplier: 5 });
    expect(partitionedSliderChanges(90, 120, 0, output)).toEqual({ frame_generation_enabled: false });
    for (const ignored of [undefined, null, Number.NaN, -1, 0, 45.5, 120, 144]) {
      expect(partitionedOutputFps(120, ignored)).toBe(120);
    }
  });

  test("distinguishes an exact double from nearby whole-FPS slider positions", () => {
    expect([44, 45, 46].map((fps) => partitionedRatio(partitionedSplit(fps, 3, 90))))
      .toEqual(["2.05", "2", "1.96"]);
    expect(partitionedRatio(partitionedSplit(48, 3, 95))).toBe("1.98");
    expect(partitionedRatio(partitionedSplit(50, 3, 90))).toBe("1.8");
  });

  test("uses the detected display rate, or 120 Hz when both sources are unavailable", () => {
    expect(partitionedRefreshHz(90)).toBe(90);
    expect(partitionedRefreshHz(119.88)).toBe(120);
    expect(partitionedRefreshHz(null)).toBe(120);
    expect(partitionedRefreshHz(0)).toBe(120);
    expect(partitionedRefreshHz(1)).toBe(120);
    expect(partitionedRefreshHz(Number.NaN)).toBe(120);
    expect(partitionedRefreshHz(1001)).toBe(120);
    expect(partitionedRefreshHz(144)).toBe(144);
    expect(partitionedSliderChanges(30, 90).multiplier).toBe(3);
    expect(gameFpsLimitChanges(30, { adaptive: false, partitioned_real_fps: 45 }, 90).multiplier).toBe(3);
  });

  test("picks the smallest multiplier that fills the display", () => {
    expect([24, 30, 40, 50, 60, 70, 119].map((fps) => partitionedMultiplier(fps, 120))).toEqual([
      5, 4, 3, 3, 2, 2, 2,
    ]);
    expect(partitionedMultiplier(45, 90)).toBe(2);
    expect(partitionedRealFpsMinimum(120)).toBe(24);
    expect(partitionedRealFpsMinimum(90)).toBe(18);
  });

  test("shows the split the Renderer delivers: the refresh rate or real FPS times the multiplier", () => {
    expect(partitionedSplit(50, 3, 120)).toEqual({ real: 50, generated: 70, multiplier: 3 });
    expect(partitionedSplit(60, 3, 120)).toEqual({ real: 60, generated: 60, multiplier: 3 });
    expect(partitionedSplit(30, 3, 120)).toEqual({ real: 30, generated: 60, multiplier: 3 });
    expect(partitionedSplit(100, 2, 90)).toEqual({ real: 90, generated: 0, multiplier: 2 });
  });
});
