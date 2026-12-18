import { useEffect, useState } from "react";
import {
  checkScalingModel,
  checkFrameGenerationModel,
  type ModelStatusResult,
} from "../api/makoApi";
import type { ConfigurationData } from "../config/configSchema";
import { LSFG_MODEL_NEXT } from "../config/frameGenerationModelChoice";
import { selectedLosslessModels } from "../config/losslessModelSelection";
import { effectiveScalingMethod } from "../config/ultraPerformancePreset";
import {
  MODEL_STATUS_DEBOUNCE_MS,
  MODEL_STATUS_POLL_INTERVAL_MS,
} from "../config/uiTiming";

interface ModelStatuses {
  ls1: ModelStatusResult | null;
  lsfg: ModelStatusResult | null;
}
const EMPTY_STATUS: ModelStatuses = { ls1: null, lsfg: null };

async function inspect(action: () => Promise<ModelStatusResult>) {
  try {
    const status = await action();
    return {
      compatible:
        typeof status.compatible === "boolean" ? status.compatible : null,
      reason: typeof status.reason === "string" ? status.reason : null,
      tested: typeof status.tested === "boolean" ? status.tested : null,
      branch_advice:
        typeof status.branch_advice === "string" ? status.branch_advice : null,
    };
  } catch {
    // An older/missing backend is not proof that the model has failed.
    return {
      compatible: null,
      reason: "inspection-unavailable",
      tested: null,
      branch_advice: null,
    };
  }
}

export function useModelStatus(
  config: ConfigurationData,
  enabled: boolean,
  editor?: readonly [profileName: string, powerMode?: string],
): ModelStatuses {
  const method = effectiveScalingMethod(config);
  const selected = selectedLosslessModels(config);
  const ls1 = enabled && selected.scaling;
  const lsfg = enabled && selected.frameGeneration;
  const allowFp16 = lsfg && config.allow_fp16;
  // Probe the selected LSFG model; only LSFG Next is named, so LSFG 3.1
  // checks keep working with an older backend.
  const lsfgNext = lsfg && config.lsfg_model === LSFG_MODEL_NEXT;
  const key = JSON.stringify([
    editor,
    config.dll,
    ls1,
    method,
    config.scaling_sharpness,
    lsfg,
    allowFp16,
    lsfgNext,
  ]);
  const [result, setResult] = useState<
    (ModelStatuses & { key: string }) | null
  >(null);

  useEffect(() => {
    setResult(null);
    if (!ls1 && !lsfg) return;
    let active = true;
    let timer: ReturnType<typeof setTimeout>;
    const refresh = async () => {
      // One sequence prevents competing inspector requests and translation queues.
      const fgStatus = lsfg
        ? await inspect(() =>
            lsfgNext
              ? checkFrameGenerationModel(config.dll, allowFp16, LSFG_MODEL_NEXT)
              : checkFrameGenerationModel(config.dll, allowFp16),
          )
        : null;
      if (!active) return;
      const scalingStatus = ls1
        ? await inspect(() =>
            checkScalingModel(
              config.dll,
              method,
              config.scaling_sharpness,
              false,
            ),
          )
        : null;
      if (active) {
        setResult({ key, ls1: scalingStatus, lsfg: fgStatus });
        timer = setTimeout(refresh, MODEL_STATUS_POLL_INTERVAL_MS);
      }
    };
    timer = setTimeout(refresh, MODEL_STATUS_DEBOUNCE_MS);
    return () => {
      active = false;
      clearTimeout(timer);
    };
  }, [
    ls1,
    lsfg,
    key,
    config.dll,
    method,
    config.scaling_sharpness,
    allowFp16,
    lsfgNext,
  ]);

  return (ls1 || lsfg) && result?.key === key ? result : EMPTY_STATUS;
}
