import {
  FRAME_GENERATION_MODEL,
  LSFG_MODEL,
  PERFORMANCE_MODE,
  type ConfigurationData,
} from "./configSchema";
import t from "../i18n/i18n";

/** Saved `lsfg_model` values; the `lsfg-next` ID stays when LSFG Next is renamed. */
export const LSFG_MODEL_3_1 = "lsfg-3.1";
export const LSFG_MODEL_NEXT = "lsfg-next";

/**
 * Model picker entries. LSFG 3.1 Quality and LSFG 3.1 Performance share the
 * restart-bound `lossless-scaling` model and `lsfg-3.1` LSFG model, and differ
 * only by the live `performance_mode` field. LSFG Next is a restart-bound LSFG
 * model of its own.
 */
export type FrameGenerationModelChoice =
  | "mako-fg"
  | "lsfg-quality"
  | "lsfg-performance"
  | "lsfg-next";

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
  if (config.lsfg_model === LSFG_MODEL_NEXT) return "lsfg-next";
  return config.ultra_performance || config.performance_mode
    ? "lsfg-performance"
    : "lsfg-quality";
}

/**
 * LSFG Next sits directly below MAKO FG. Ultra Performance always runs LSFG 3.1
 * Performance, so it hides LSFG 3.1 Quality.
 */
export function frameGenerationModelChoices(
  config: ModelChoiceConfig,
): FrameGenerationModelChoice[] {
  return config.ultra_performance
    ? ["mako-fg", "lsfg-next", "lsfg-performance"]
    : ["mako-fg", "lsfg-next", "lsfg-quality", "lsfg-performance"];
}

/**
 * MAKO FG keeps the saved LSFG fields; an LSFG entry writes its fields
 * atomically. LSFG Next leaves the LSFG 3.1 variant in `performance_mode`.
 */
export function frameGenerationModelChoiceChanges(
  choice: FrameGenerationModelChoice,
): Partial<ConfigurationData> {
  if (choice === "mako-fg") return { [FRAME_GENERATION_MODEL]: "mako-fg" };
  if (choice === "lsfg-next") {
    return {
      [FRAME_GENERATION_MODEL]: "lossless-scaling",
      [LSFG_MODEL]: LSFG_MODEL_NEXT,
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
    case "lsfg-next":
      return t("LIVE_STATUS_MODEL_LSFG_NEXT", "LSFG Next");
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
    case "lsfg-next":
      return t("CONFIG_FG_MODEL_LSFG_NEXT", "LSFG Next");
    default:
      return "MAKO FG";
  }
}
