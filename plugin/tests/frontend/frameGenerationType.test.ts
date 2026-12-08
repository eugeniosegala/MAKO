import { describe, expect, test } from "vitest";

import { getDefaults } from "../../src/config/configSchema";
import {
  frameGenerationType,
  frameGenerationTypeChanges,
  partitionedDefaultRealFps,
  partitionedSplit,
} from "../../src/config/frameGenerationType";

describe("Frame Generation Type", () => {
  test("reads the type from the settings the Renderer already uses", () => {
    const defaults = getDefaults();
    expect(frameGenerationType({ ...defaults, adaptive: false, base_fps_cap: 0 })).toBe("fixed");
    expect(frameGenerationType({ ...defaults, adaptive: false, base_fps_cap: 50 })).toBe("partitioned");
    expect(frameGenerationType({ ...defaults, adaptive: true, base_fps_cap: 50 })).toBe("fractional");
    // Whole-number Adaptive opens as Fractional, with Steady Base Cap on.
    const steady = { ...defaults, adaptive: true, adaptive_auto_base_fps_cap: true };
    expect(frameGenerationType(steady)).toBe("fractional");
  });

  test("writes only existing settings", () => {
    const defaults = getDefaults();
    expect(frameGenerationTypeChanges("fixed", { ...defaults, base_fps_cap: 50 })).toEqual({
      adaptive: false,
      base_fps_cap: 0,
    });
    expect(
      frameGenerationTypeChanges("partitioned", { ...defaults, multiplier: 3, base_fps_cap: 0 }),
    ).toEqual({
      adaptive: false,
      base_fps_cap: 40,
      adaptive_fractional_real_frame_priority: "auto",
      dynamic_cadence_recovery: false,
    });
    expect(
      frameGenerationTypeChanges("partitioned", { ...defaults, multiplier: 3, base_fps_cap: 50 })
        .base_fps_cap,
    ).toBe(50);
    expect(frameGenerationTypeChanges("fractional", defaults)).toEqual({
      adaptive: true,
      adaptive_auto_base_fps_cap: false,
      dynamic_cadence_recovery: false,
    });
  });

  test("starts Partitioned from the even 120 Hz split", () => {
    expect([2, 3, 4, 5].map(partitionedDefaultRealFps)).toEqual([60, 40, 30, 24]);
  });

  test("shows the split the Renderer delivers: the refresh rate or real FPS times the multiplier", () => {
    expect(partitionedSplit(50, 3, 120)).toEqual({ refresh: 120, real: 50, generated: 70, ratio: "2.4" });
    expect(partitionedSplit(30, 3, 120)).toEqual({ refresh: 120, real: 30, generated: 60, ratio: "3" });
    expect(partitionedSplit(100, 2, 90)).toEqual({ refresh: 90, real: 90, generated: 0, ratio: "1" });
  });
});
