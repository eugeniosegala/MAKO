import { useMemo } from "react";
import type { ModelStatusResult } from "../api/makoApi";
import type { ConfigurationData } from "../config/configSchema";
import { selectedLosslessModels } from "../config/losslessModelSelection";
import type { ModelWarningProps } from "../components/ModelWarning";

interface ModelStatuses {
  lsfg: ModelStatusResult | null;
  ls1: ModelStatusResult | null;
}

interface ModelWarningOptions extends Partial<ModelStatuses> {
  config: ConfigurationData;
  enabled: boolean;
  dllMissing: boolean;
}

export interface ModelWarningState extends ModelStatuses {
  warning: Required<ModelWarningProps>;
}

const NO_WARNING: Required<ModelWarningProps> = {
  dllMissing: false,
  lsfg: null,
  ls1: null,
  lsfgIncompatible: false,
  ls1Incompatible: false,
  lsfgUntested: false,
  ls1Untested: false,
  branchAdvice: null,
};

const confirmedFailure = (status: ModelStatusResult | null | undefined) =>
  status?.compatible === false && status.reason !== "dll-unavailable";
const untested = (status: ModelStatusResult | null | undefined) =>
  status?.compatible === true && status.tested === false;

/**
 * Explain the selected Lossless Scaling models without changing them. A failed,
 * untested or missing model keeps the saved choice: the Renderer runs MAKO FG or
 * MAKO Scaler instead of a failed model, and the choice resumes once a later
 * check passes, for example after switching Lossless Scaling's Steam branch.
 */
export function useModelWarnings({
  config,
  enabled,
  dllMissing,
  lsfg = null,
  ls1 = null,
}: ModelWarningOptions): ModelWarningState {
  return useMemo(() => {
    if (!enabled) return { lsfg: null, ls1: null, warning: NO_WARNING };
    const shown = selectedLosslessModels(config);
    const fg = shown.frameGeneration ? lsfg : null;
    const scaling = shown.scaling ? ls1 : null;
    const present = !dllMissing;
    const lsfgIncompatible = present && confirmedFailure(fg);
    const ls1Incompatible = present && confirmedFailure(scaling);
    const lsfgUntested = present && untested(fg);
    const ls1Untested = present && untested(scaling);
    // mako-cli names the branch only for a failed or untested model, and not
    // when the DLL is already on it.
    const advised = [
      lsfgIncompatible || lsfgUntested ? fg?.branch_advice : null,
      ls1Incompatible || ls1Untested ? scaling?.branch_advice : null,
    ].find((branch): branch is string => typeof branch === "string");
    return {
      lsfg: fg,
      ls1: scaling,
      warning: {
        dllMissing: dllMissing && (shown.frameGeneration || shown.scaling),
        lsfg: fg,
        ls1: scaling,
        lsfgIncompatible,
        ls1Incompatible,
        lsfgUntested,
        ls1Untested,
        branchAdvice: advised ?? null,
      },
    };
  }, [config, enabled, dllMissing, lsfg, ls1]);
}
