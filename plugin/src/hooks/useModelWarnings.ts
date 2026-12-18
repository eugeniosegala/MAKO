import { useMemo } from "react";
import type { ModelStatusResult } from "../api/makoApi";
import type { ConfigurationData } from "../config/configSchema";
import { LSFG_MODEL_NEXT } from "../config/frameGenerationModelChoice";
import { selectedLosslessModels } from "../config/losslessModelSelection";

interface ModelStatuses {
  lsfg: ModelStatusResult | null;
  ls1: ModelStatusResult | null;
}

interface ModelWarningOptions extends Partial<ModelStatuses> {
  config: ConfigurationData;
  enabled: boolean;
  dllMissing: boolean;
}

/** What one model picker explains about its selected Lossless Scaling model. */
export interface ModelFamilyWarning {
  /** Lossless.dll was not found, so the Renderer runs the MAKO model instead. */
  missing: boolean;
  /** The check failed, so the Renderer runs the MAKO model instead. */
  incompatible: boolean;
  /**
   * LSFG Next is not in this Lossless Scaling version, so the Renderer runs
   * MAKO FG instead. Replaces `incompatible` for LSFG Next.
   */
  lsfgNextUnavailable: boolean;
  /** The model runs, but MAKO was not tested with these shaders. */
  untested: boolean;
  /** The check could not finish; the saved choice is unchanged. */
  unverified: boolean;
  /** Steam branch to suggest; null when switching branch would not help. */
  branchAdvice: string | null;
}

export interface ModelWarnings {
  frameGeneration: ModelFamilyWarning;
  scaling: ModelFamilyWarning;
}

const NO_FAMILY_WARNING: ModelFamilyWarning = {
  missing: false,
  incompatible: false,
  lsfgNextUnavailable: false,
  untested: false,
  unverified: false,
  branchAdvice: null,
};

const NO_WARNING: ModelWarnings = {
  frameGeneration: NO_FAMILY_WARNING,
  scaling: NO_FAMILY_WARNING,
};

function familyWarning(
  shown: boolean,
  dllMissing: boolean,
  status: ModelStatusResult | null,
  lsfgNext = false,
): ModelFamilyWarning {
  if (!shown) return NO_FAMILY_WARNING;
  const missing =
    dllMissing ||
    (status?.compatible === false && status.reason === "dll-unavailable");
  if (missing) return { ...NO_FAMILY_WARNING, missing };
  const failed = status?.compatible === false;
  const untested = status?.compatible === true && status.tested === false;
  // mako-cli names the branch only for a failed or untested model, and not
  // when the DLL is already on it.
  const advice =
    (failed || untested) && typeof status?.branch_advice === "string"
      ? status.branch_advice
      : null;
  return {
    missing,
    incompatible: failed && !lsfgNext,
    lsfgNextUnavailable: failed && lsfgNext,
    untested,
    unverified:
      status?.compatible == null && status?.reason === "inspection-unavailable",
    branchAdvice: advice,
  };
}

/**
 * Explain each visible picker's Lossless Scaling model without changing it.
 * Every model stays selectable: a missing or failed model keeps the saved choice
 * while the Renderer runs MAKO FG or MAKO Scaler instead, and the choice resumes
 * once a later check passes, for example after installing Lossless Scaling.
 */
export function useModelWarnings({
  config,
  enabled,
  dllMissing,
  lsfg = null,
  ls1 = null,
}: ModelWarningOptions): ModelWarnings {
  return useMemo(() => {
    if (!enabled) return NO_WARNING;
    const shown = selectedLosslessModels(config);
    return {
      frameGeneration: familyWarning(
        shown.frameGeneration,
        dllMissing,
        lsfg,
        config.lsfg_model === LSFG_MODEL_NEXT,
      ),
      scaling: familyWarning(shown.scaling, dllMissing, ls1),
    };
  }, [config, enabled, dllMissing, lsfg, ls1]);
}
