import { useEffect, useRef, useState } from "react";
import type { ModelStatusResult } from "../api/makoApi";
import type {
  ConfigurationData,
  ConfigurationPatch,
} from "../config/configSchema";
import { selectedLosslessModels } from "../config/losslessModelSelection";

interface ModelStatuses {
  lsfg: ModelStatusResult | null;
  ls1: ModelStatusResult | null;
}

interface ModelFallbackState extends ModelStatuses {
  warning: ModelStatuses & {
    dllMissing: boolean;
    lsfgIncompatible: boolean;
    ls1Incompatible: boolean;
  };
}

interface ModelFallbackOptions {
  config: ConfigurationData;
  profileName: string;
  powerMode?: string;
  enabled: boolean;
  dllMissing: boolean;
  dllDetected: boolean;
  lsfg?: ModelStatusResult | null;
  ls1?: ModelStatusResult | null;
  saveConfigChanges: (changes: ConfigurationPatch) => Promise<void>;
}

const confirmedFailure = (status: ModelStatusResult | null | undefined) =>
  status?.compatible === false && status.reason !== "dll-unavailable";

/** Repair confirmed unavailable selections through the ordinary profile writer. */
export function useModelFallback({
  config,
  profileName,
  powerMode,
  enabled,
  dllMissing,
  dllDetected,
  lsfg,
  ls1,
  saveConfigChanges,
}: ModelFallbackOptions): ModelFallbackState {
  const scope = JSON.stringify([
    profileName,
    powerMode,
    config.dll,
    config.allow_fp16,
    config.scaling_sharpness,
  ]);
  const [notice, setNotice] = useState<
    (ModelStatuses & { scope: string; detected: boolean }) | null
  >(null);
  const lastRequest = useRef<{
    key: string;
    detected: boolean;
    fg: boolean;
    scaling: boolean;
  } | null>(null);
  const shown = selectedLosslessModels(config);
  // A missing DLL can return, as an unmounted SD card does, so the saved choice
  // stays and the Renderer uses MAKO until then.
  const changeFg =
    shown.frameGeneration && !dllMissing && confirmedFailure(lsfg);
  const changeScaling = shown.scaling && !dllMissing && confirmedFailure(ls1);

  useEffect(() => {
    lastRequest.current = null;
    setNotice((previous) => (previous?.scope === scope ? previous : null));
  }, [scope]);

  useEffect(() => {
    const previous = lastRequest.current;
    if (dllMissing) setNotice(null);
    if (
      previous &&
      (dllMissing ||
        (!previous.detected
          ? dllDetected
          : (!previous.fg || lsfg?.compatible === true) &&
            (!previous.scaling || ls1?.compatible === true)))
    )
      lastRequest.current = null;
    if (!enabled || (!changeFg && !changeScaling)) return;
    const request = JSON.stringify([
      scope,
      config.frame_generation_model,
      config.scaling_method,
      changeFg,
      changeScaling,
    ]);
    // A failed save is reconciled by the writer; do not create an automatic retry loop.
    if (lastRequest.current?.key === request) return;
    lastRequest.current = {
      key: request,
      detected: dllDetected,
      fg: changeFg,
      scaling: changeScaling,
    };
    const changes: ConfigurationPatch = {};
    if (changeFg) changes.frame_generation_model = "mako-fg";
    if (changeScaling) changes.scaling_method = "mako";
    setNotice((previous) => {
      const remembered =
        previous?.scope === scope && previous.detected === dllDetected
          ? previous
          : null;
      return {
        scope,
        detected: dllDetected,
        lsfg: changeFg ? (lsfg ?? null) : (remembered?.lsfg ?? null),
        ls1: changeScaling ? (ls1 ?? null) : (remembered?.ls1 ?? null),
      };
    });
    void saveConfigChanges(changes);
  }, [
    enabled,
    scope,
    changeFg,
    changeScaling,
    config.frame_generation_model,
    config.scaling_method,
    dllMissing,
    dllDetected,
    lsfg,
    ls1,
    saveConfigChanges,
  ]);

  // Keep a replaced failure after the saved selection changes, scoped to this editor/source.
  const current =
    enabled &&
    !dllMissing &&
    notice?.scope === scope &&
    !(!notice.detected && dllDetected)
      ? notice
      : null;
  if (!enabled)
    return {
      lsfg: null,
      ls1: null,
      warning: {
        dllMissing: false,
        lsfg: null,
        ls1: null,
        lsfgIncompatible: false,
        ls1Incompatible: false,
      },
    };
  const fgStatus = lsfg ?? current?.lsfg ?? null;
  const scalingStatus = ls1 ?? current?.ls1 ?? null;
  const showIncompatibility = !dllMissing && !config.disable_mako;
  return {
    lsfg: fgStatus,
    ls1: scalingStatus,
    warning: {
      dllMissing: dllMissing && (shown.frameGeneration || shown.scaling),
      lsfg: shown.frameGeneration ? (lsfg ?? null) : null,
      ls1: shown.scaling ? (ls1 ?? null) : null,
      lsfgIncompatible:
        showIncompatibility &&
        config.frame_generation_provisioned &&
        confirmedFailure(fgStatus),
      ls1Incompatible:
        showIncompatibility &&
        config.scaling_enabled &&
        !config.ultra_performance &&
        confirmedFailure(scalingStatus),
    },
  };
}
