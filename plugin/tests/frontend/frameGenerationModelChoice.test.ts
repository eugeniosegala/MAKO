import { describe, expect, test } from "vitest";

import { getDefaults } from "../../src/config/configSchema";
import {
  frameGenerationModelChoice,
  frameGenerationModelChoiceChanges,
  frameGenerationModelChoices,
  frameGenerationModelLabel,
  frameGenerationModelShortLabel,
} from "../../src/config/frameGenerationModelChoice";

const lsfg = { ...getDefaults(), frame_generation_model: "lossless-scaling" };
const lsfg4 = { ...lsfg, lsfg_model: "lsfg-4" };

describe("Frame Generation model picker", () => {
  test("derives one choice from the model and the effective lighter LSFG variant", () => {
    expect(getDefaults().lsfg_model).toBe("lsfg-3.1");
    expect(frameGenerationModelChoice(getDefaults())).toBe("mako-fg");
    expect(
      frameGenerationModelChoice({ ...getDefaults(), performance_mode: true }),
    ).toBe("mako-fg");
    expect(frameGenerationModelChoice(lsfg)).toBe("lsfg-quality");
    expect(frameGenerationModelChoice({ ...lsfg, performance_mode: true })).toBe(
      "lsfg-performance",
    );
    expect(frameGenerationModelChoice({ ...lsfg, ultra_performance: true })).toBe(
      "lsfg-performance",
    );
  });

  test("derives LSFG 4 from the saved LSFG model, whatever the LSFG 3.1 variant", () => {
    expect(frameGenerationModelChoice(lsfg4)).toBe("lsfg-4");
    expect(
      frameGenerationModelChoice({ ...lsfg4, performance_mode: true }),
    ).toBe("lsfg-4");
    expect(
      frameGenerationModelChoice({ ...lsfg4, ultra_performance: true }),
    ).toBe("lsfg-4");
    // MAKO FG keeps a saved LSFG 4 choice behind it.
    expect(
      frameGenerationModelChoice({ ...lsfg4, frame_generation_model: "mako-fg" }),
    ).toBe("mako-fg");
  });

  test("hides LSFG 3.1 Quality while Ultra Performance forces the lighter model", () => {
    // LSFG 4 sits directly below MAKO FG.
    expect(frameGenerationModelChoices(lsfg)).toEqual([
      "mako-fg",
      "lsfg-4",
      "lsfg-quality",
      "lsfg-performance",
    ]);
    expect(frameGenerationModelChoices({ ...lsfg, ultra_performance: true })).toEqual([
      "mako-fg",
      "lsfg-4",
      "lsfg-performance",
    ]);
    expect(
      frameGenerationModelChoices({ ...lsfg4, ultra_performance: true }),
    ).toContain(frameGenerationModelChoice({ ...lsfg4, ultra_performance: true }));
  });

  test("names LSFG 3.1 and LSFG 4 in the picker", () => {
    expect(frameGenerationModelLabel("mako-fg")).toBe("MAKO FG");
    expect(frameGenerationModelLabel("lsfg-quality")).toBe("LSFG 3.1 Quality");
    expect(frameGenerationModelLabel("lsfg-performance")).toBe(
      "LSFG 3.1 Performance",
    );
    expect(frameGenerationModelLabel("lsfg-4")).toBe("LSFG 4");
  });

  test("shortens LSFG names for the live status", () => {
    expect(frameGenerationModelShortLabel("mako-fg")).toBe("MAKO FG");
    expect(frameGenerationModelShortLabel("lsfg-quality")).toBe("LSFG 3.1 Q");
    expect(frameGenerationModelShortLabel("lsfg-performance")).toBe("LSFG 3.1 P");
    expect(frameGenerationModelShortLabel("lsfg-4")).toBe("LSFG 4");
  });

  test("writes LSFG variants atomically and keeps them saved behind MAKO FG", () => {
    expect(frameGenerationModelChoiceChanges("mako-fg")).toEqual({
      frame_generation_model: "mako-fg",
    });
    expect(frameGenerationModelChoiceChanges("lsfg-quality")).toEqual({
      frame_generation_model: "lossless-scaling",
      lsfg_model: "lsfg-3.1",
      performance_mode: false,
    });
    expect(frameGenerationModelChoiceChanges("lsfg-performance")).toEqual({
      frame_generation_model: "lossless-scaling",
      lsfg_model: "lsfg-3.1",
      performance_mode: true,
    });
  });

  test("selects LSFG 4 without changing the saved LSFG 3.1 variant", () => {
    expect(frameGenerationModelChoiceChanges("lsfg-4")).toEqual({
      frame_generation_model: "lossless-scaling",
      lsfg_model: "lsfg-4",
    });
    const performance = {
      ...lsfg,
      performance_mode: true,
      ...frameGenerationModelChoiceChanges("lsfg-4"),
    };
    expect(performance.performance_mode).toBe(true);
    expect(
      frameGenerationModelChoice({
        ...performance,
        ...frameGenerationModelChoiceChanges("lsfg-performance"),
      }),
    ).toBe("lsfg-performance");
  });
});
