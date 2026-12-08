import { describe, expect, test } from "vitest";

import { getDefaults } from "../../src/config/configSchema";
import {
  frameGenerationType,
  frameGenerationTypeChanges,
  partitionedDefaultRealFps,
  partitionedEffectiveRealFps,
  partitionedRealFpsChanges,
  partitionedSplit,
} from "../../src/config/frameGenerationType";

describe("Frame Generation Type", () => {
  test("reads the type without the Game FPS Limit", () => {
    const defaults = getDefaults();
    const fixedWithLimit = { ...defaults, adaptive: false, base_fps_cap: 50 };
    expect(frameGenerationType(fixedWithLimit)).toBe("fixed");
    const partitioned = { ...defaults, adaptive: false, partitioned_real_fps: 50 };
    expect(frameGenerationType(partitioned)).toBe("partitioned");
    const fractional = { ...defaults, adaptive: true, partitioned_real_fps: 50 };
    expect(frameGenerationType(fractional)).toBe("fractional");
    // Whole-number Adaptive opens as Fractional, with Steady Base Cap on.
    const steady = { ...defaults, adaptive: true, adaptive_auto_base_fps_cap: true };
    expect(frameGenerationType(steady)).toBe("fractional");
  });

  test("leaves the Game FPS Limit alone when the type changes", () => {
    const defaults = getDefaults();
    const partitioned = { ...defaults, partitioned_real_fps: 50, base_fps_cap: 45 };
    expect(frameGenerationTypeChanges("fixed", partitioned)).toEqual({
      adaptive: false,
      partitioned_real_fps: 0,
    });
    const fixed = { ...defaults, multiplier: 3, partitioned_real_fps: 0 };
    expect(frameGenerationTypeChanges("partitioned", fixed)).toEqual({
      adaptive: false,
      partitioned_real_fps: 40,
      dynamic_cadence_recovery: false,
    });
    expect(
      frameGenerationTypeChanges("partitioned", { ...fixed, partitioned_real_fps: 50 })
        .partitioned_real_fps,
    ).toBe(50);
    expect(frameGenerationTypeChanges("fractional", defaults)).toEqual({
      adaptive: true,
      adaptive_auto_base_fps_cap: false,
      dynamic_cadence_recovery: false,
    });
    expect(partitionedRealFpsChanges(55)).toEqual({
      partitioned_real_fps: 55,
      dynamic_cadence_recovery: false,
    });
  });

  test("applies the lower of Real FPS and the Game FPS Limit", () => {
    expect(partitionedEffectiveRealFps({ partitioned_real_fps: 60, base_fps_cap: 0 })).toBe(60);
    expect(partitionedEffectiveRealFps({ partitioned_real_fps: 60, base_fps_cap: 45 })).toBe(45);
    expect(partitionedEffectiveRealFps({ partitioned_real_fps: 60, base_fps_cap: 90 })).toBe(60);
  });

  test("starts Partitioned from the even 120 Hz split", () => {
    expect([2, 3, 4, 5].map(partitionedDefaultRealFps)).toEqual([60, 40, 30, 24]);
  });

  test("shows the split the Renderer delivers: the refresh rate or real FPS times the multiplier", () => {
    expect(partitionedSplit(50, 3, 120)).toEqual({ refresh: 120, real: 50, generated: 70, ratio: "2.4" });
    expect(partitionedSplit(60, 3, 120)).toEqual({ refresh: 120, real: 60, generated: 60, ratio: "2" });
    expect(partitionedSplit(30, 3, 120)).toEqual({ refresh: 120, real: 30, generated: 60, ratio: "3" });
    expect(partitionedSplit(100, 2, 90)).toEqual({ refresh: 90, real: 90, generated: 0, ratio: "1" });
  });
});
