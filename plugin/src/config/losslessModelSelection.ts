import {
  SCALING_METHOD_LS1,
  SCALING_METHOD_LS1_PERFORMANCE,
  type ConfigurationData,
} from "./configSchema";
import { effectiveScalingMethod } from "./ultraPerformancePreset";

export interface LosslessModelSelection {
  frameGeneration: boolean;
  scaling: boolean;
}

/**
 * Lossless Scaling models the editor shows as selected. The FG model picker
 * appears only while Frame Generation is enabled before launch, and the scaling
 * method only while scaling is on; Ultra Performance forces MAKO Scaler.
 */
export function selectedLosslessModels(
  config: ConfigurationData,
): LosslessModelSelection {
  if (config.disable_mako) return { frameGeneration: false, scaling: false };
  const method = effectiveScalingMethod(config);
  return {
    frameGeneration:
      config.frame_generation_provisioned &&
      config.frame_generation_model === "lossless-scaling",
    scaling:
      config.scaling_enabled &&
      (method === SCALING_METHOD_LS1 ||
        method === SCALING_METHOD_LS1_PERFORMANCE),
  };
}
