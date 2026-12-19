import {
  FRAME_GENERATION_MODEL,
  LSFG_MODEL,
  PERFORMANCE_MODE,
  type ConfigurationData,
} from "./configSchema";
import t from "../i18n/i18n";

/** Saved `lsfg_model` values. */
export const LSFG_MODEL_3_1 = "lsfg-3.1";
export const LSFG_MODEL_4_0 = "lsfg-4.0";

/**
 * Model picker entries. LSFG 3.1 Quality and LSFG 3.1 Performance share the
 * restart-bound `lossless-scaling` model and `lsfg-3.1` LSFG model, and differ
 * only by the live `performance_mode` field. LSFG 4.0 is a restart-bound LSFG
 * model of its own.
 */
export type FrameGenerationModelChoice =
  | "mako-fg"
  | "lsfg-quality"
  | "lsfg-performance"
  | "lsfg-4.0";

type ModelChoiceConfig = Pick<
  ConfigurationData,
  | "frame_generation_model"
  | "lsfg_model"
  | "performance_mode"
  | "ultra_performance"
>;

export function frameGenerationModelChoice(
  config: ModelChoiceConfig,
): FrameGenerationModelChoice {
  if (config.frame_generation_model === "mako-fg") return "mako-fg";
  if (config.lsfg_model === LSFG_MODEL_4_0) return "lsfg-4.0";
  return config.ultra_performance || config.performance_mode
    ? "lsfg-performance"
    : "lsfg-quality";
}

/**
 * LSFG 4.0 sits directly below MAKO FG. Ultra Performance always runs LSFG 3.1
 * Performance, so it hides LSFG 3.1 Quality.
 */
export function frameGenerationModelChoices(
  config: ModelChoiceConfig,
): FrameGenerationModelChoice[] {
  return config.ultra_performance
    ? ["mako-fg", "lsfg-4.0", "lsfg-performance"]
    : ["mako-fg", "lsfg-4.0", "lsfg-quality", "lsfg-performance"];
}

/**
 * MAKO FG keeps the saved LSFG fields; an LSFG entry writes its fields
 * atomically. LSFG 4.0 leaves the LSFG 3.1 variant in `performance_mode`.
 */
export function frameGenerationModelChoiceChanges(
  choice: FrameGenerationModelChoice,
): Partial<ConfigurationData> {
  if (choice === "mako-fg") return { [FRAME_GENERATION_MODEL]: "mako-fg" };
  if (choice === "lsfg-4.0") {
    return {
      [FRAME_GENERATION_MODEL]: "lossless-scaling",
      [LSFG_MODEL]: LSFG_MODEL_4_0,
    };
  }
  return {
    [FRAME_GENERATION_MODEL]: "lossless-scaling",
    [LSFG_MODEL]: LSFG_MODEL_3_1,
    [PERFORMANCE_MODE]: choice === "lsfg-performance",
  };
}

/** Compact alias for the live status, where a full LSFG name would wrap. */
export function frameGenerationModelShortLabel(
  choice: FrameGenerationModelChoice,
): string {
  switch (choice) {
    case "lsfg-quality":
      return t("LIVE_STATUS_MODEL_LSFG_QUALITY", "LSFG 3.1 Q");
    case "lsfg-performance":
      return t("LIVE_STATUS_MODEL_LSFG_PERFORMANCE", "LSFG 3.1 P");
    case "lsfg-4.0":
      return t("LIVE_STATUS_MODEL_LSFG_4_0", "LSFG 4.0");
    default:
      return "MAKO FG";
  }
}

export function frameGenerationModelLabel(
  choice: FrameGenerationModelChoice,
): string {
  switch (choice) {
    case "lsfg-quality":
      return t("CONFIG_FG_MODEL_LSFG_QUALITY", "LSFG 3.1 Quality");
    case "lsfg-performance":
      return t("CONFIG_FG_MODEL_LSFG_PERFORMANCE", "LSFG 3.1 Performance");
    case "lsfg-4.0":
      return t("CONFIG_FG_MODEL_LSFG_4_0", "LSFG 4.0");
    default:
      return "MAKO FG";
  }
}
