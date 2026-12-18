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
const lsfgNext = { ...lsfg, lsfg_model: "lsfg-next" };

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

  test("derives LSFG Next from the saved LSFG model, whatever the LSFG 3.1 variant", () => {
    expect(frameGenerationModelChoice(lsfgNext)).toBe("lsfg-next");
    expect(
      frameGenerationModelChoice({ ...lsfgNext, performance_mode: true }),
    ).toBe("lsfg-next");
    expect(
      frameGenerationModelChoice({ ...lsfgNext, ultra_performance: true }),
    ).toBe("lsfg-next");
    // MAKO FG keeps a saved LSFG Next choice behind it.
    expect(
      frameGenerationModelChoice({ ...lsfgNext, frame_generation_model: "mako-fg" }),
    ).toBe("mako-fg");
  });

  test("hides LSFG 3.1 Quality while Ultra Performance forces the lighter model", () => {
    // LSFG Next sits directly below MAKO FG.
    expect(frameGenerationModelChoices(lsfg)).toEqual([
      "mako-fg",
      "lsfg-next",
      "lsfg-quality",
      "lsfg-performance",
    ]);
    expect(frameGenerationModelChoices({ ...lsfg, ultra_performance: true })).toEqual([
      "mako-fg",
      "lsfg-next",
      "lsfg-performance",
    ]);
    expect(
      frameGenerationModelChoices({ ...lsfgNext, ultra_performance: true }),
    ).toContain(frameGenerationModelChoice({ ...lsfgNext, ultra_performance: true }));
  });

  test("names LSFG 3.1 and LSFG Next in the picker", () => {
    expect(frameGenerationModelLabel("mako-fg")).toBe("MAKO FG");
    expect(frameGenerationModelLabel("lsfg-quality")).toBe("LSFG 3.1 Quality");
    expect(frameGenerationModelLabel("lsfg-performance")).toBe(
      "LSFG 3.1 Performance",
    );
    expect(frameGenerationModelLabel("lsfg-next")).toBe("LSFG Next");
  });

  test("shortens LSFG names for the live status", () => {
    expect(frameGenerationModelShortLabel("mako-fg")).toBe("MAKO FG");
    expect(frameGenerationModelShortLabel("lsfg-quality")).toBe("LSFG 3.1 Q");
    expect(frameGenerationModelShortLabel("lsfg-performance")).toBe("LSFG 3.1 P");
    expect(frameGenerationModelShortLabel("lsfg-next")).toBe("LSFG Next");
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

  test("selects LSFG Next without changing the saved LSFG 3.1 variant", () => {
    expect(frameGenerationModelChoiceChanges("lsfg-next")).toEqual({
      frame_generation_model: "lossless-scaling",
      lsfg_model: "lsfg-next",
    });
    const performance = {
      ...lsfg,
      performance_mode: true,
      ...frameGenerationModelChoiceChanges("lsfg-next"),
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
