import type { ConfigurationControlProps } from "./settings/types";
import type { ModelFamilyWarning } from "../hooks/useModelWarnings";
import { MakoInfo } from "./MakoInfo";
import { ModelWarning } from "./ModelWarning";
import {
  Dropdown,
  Field,
  PanelSectionRow,
  SliderField,
  ToggleField,
} from "@decky/ui";
import {
  SCALING_ANTI_ALIASING,
  SCALING_ENABLED,
  SCALING_FACTOR,
  SCALING_FACTOR_MAX,
  SCALING_FACTOR_MIN,
  SCALING_METHOD,
  SCALING_METHOD_CROSS12,
  SCALING_METHOD_CROSS12_SMAA,
  SCALING_METHOD_LS1,
  SCALING_METHOD_LS1_PERFORMANCE,
  SCALING_METHOD_MAKO,
  SCALING_METHOD_NATIVE,
  SCALING_SUPERSAMPLING,
  SCALING_SHARPNESS,
  SCALING_SHARPNESS_MAX,
  SCALING_SHARPNESS_MIN,
} from "../config/configSchema";
import t from "../i18n/i18n";
import { effectiveScalingMethod as resolveScalingMethod } from "../config/ultraPerformancePreset";
import {
  MakoExperimentalSettingLabel,
  MakoInlineTip,
  MakoRevealed,
} from "./MakoUi";

interface ScalingControlProps extends ConfigurationControlProps {
  modelWarning?: ModelFamilyWarning | null;
  disabled?: boolean;
  runtimeActivationSupported?: boolean | null;
  runtimeInactiveReason?: string | null;
  runtimeFactorCeiling?: number | null;
}

export function ScalingControl({
  config,
  modelWarning = null,
  disabled = false,
  runtimeActivationSupported = null,
  runtimeInactiveReason = null,
  runtimeFactorCeiling = null,
  onConfigChange,
}: ScalingControlProps) {
  const effectiveScalingMethod = resolveScalingMethod(config);
  const scalerActive = effectiveScalingMethod !== SCALING_METHOD_NATIVE;
  const cross12Active =
    effectiveScalingMethod === SCALING_METHOD_CROSS12 ||
    effectiveScalingMethod === SCALING_METHOD_CROSS12_SMAA;
  const runningSurfaceUnsupported =
    runtimeActivationSupported === false ||
    runtimeInactiveReason === "gamescope-wsi-surface-unproven";
  const unavailableControlClassName = runningSurfaceUnsupported
    ? "MAKO_ScalingUnavailableControl"
    : undefined;
  const steppedRuntimeCeiling =
    runtimeFactorCeiling === null
      ? null
      : Math.max(
          SCALING_FACTOR_MIN,
          Math.min(
            SCALING_FACTOR_MAX,
            Math.floor((runtimeFactorCeiling + 0.0001) * 10) / 10,
          ),
        );
  const factorMaximum =
    !config.scaling_supersampling && steppedRuntimeCeiling !== null
      ? steppedRuntimeCeiling
      : SCALING_FACTOR_MAX;
  const displayedFactor = Math.min(config.scaling_factor, factorMaximum);
  const factorLimited =
    !config.scaling_supersampling && factorMaximum < SCALING_FACTOR_MAX;
  const factorHasNoHeadroom =
    !config.scaling_supersampling &&
    factorMaximum <= SCALING_FACTOR_MIN + 0.0001;
  const scalingMethodOptions = [
    {
      data: SCALING_METHOD_NATIVE,
      label: t("SCALING_METHOD_NATIVE", "Native Resolution"),
    },
    {
      data: SCALING_METHOD_MAKO,
      label: t("SCALING_METHOD_MAKO", "MAKO Scaler"),
    },
    {
      data: SCALING_METHOD_CROSS12,
      label: t("SCALING_METHOD_CROSS12", "Cross12"),
    },
    {
      data: SCALING_METHOD_CROSS12_SMAA,
      label: t("SCALING_METHOD_CROSS12_SMAA", "Cross12 + SMAA"),
    },
    {
      data: SCALING_METHOD_LS1,
      label: t("SCALING_METHOD_LS1", "LS1 Quality"),
    },
    {
      data: SCALING_METHOD_LS1_PERFORMANCE,
      label: t("SCALING_METHOD_LS1_PERFORMANCE", "LS1 Performance"),
    },
  ];

  return (
    <>
      <style>{`
        .MAKO_ScalingUnavailableControl {
          filter: grayscale(1);
        }
      `}</style>
      <PanelSectionRow>
        <ToggleField
          label={
            <MakoExperimentalSettingLabel
              label={t("SCALING_ENABLED", "Enable Scaling (Restart)")}
              badgeLabel={t("EXPERIMENTAL_LABEL", "Experimental")}
            />
          }
          description={t(
            "SCALING_ENABLED_DESC",
            "Enable before launch for Lossless Scaling or MAKO Scaler; off disables scaling. Test Fullscreen, Borderless Fullscreen, or Windowed if Scaling does not work.",
          )}
          checked={config.scaling_enabled}
          disabled={disabled}
          bottomSeparator={config.scaling_enabled ? undefined : "none"}
          onChange={(value) => onConfigChange(SCALING_ENABLED, value)}
        />
      </PanelSectionRow>

      {config.scaling_enabled && (
        <>
          <PanelSectionRow>
            <Field
              label={t("SCALING_METHOD", "Scaling Method")}
              description={
                <>
                  <MakoInfo>
                    {t(
                      "SCALING_METHOD_DESC",
                      "Choose the scaling model. You can change it while the game is running.",
                    )}
                  </MakoInfo>
                  {cross12Active && (
                    <MakoInlineTip tone="info">
                      {effectiveScalingMethod === SCALING_METHOD_CROSS12_SMAA
                          ? t(
                            "SCALING_METHOD_CROSS12_SMAA_TIP",
                            "Cross12 + SMAA smooths edges before scaling. It reconstructs SDR 8-bit images at exact ratios — 2x, 1.5x, 4:3, 1.25x and 1.2x — with optional fused sharpening, for example 720p → 1080p, 800p → 1200p or 1080p → 1440p. Other scale ratios, HDR output, or unsupported GPUs use MAKO Scaler instead; Live Status reports the fallback.",
                          )
                        : t(
                            "SCALING_METHOD_CROSS12_TIP",
                            "Cross12 reconstructs SDR 8-bit images at exact ratios — 2x, 1.5x, 4:3, 1.25x and 1.2x — with optional fused sharpening, for example 720p → 1080p, 800p → 1200p or 1080p → 1440p. Other scale ratios, HDR output, or unsupported GPUs use MAKO Scaler instead; Live Status reports the fallback.",
                          )}
                    </MakoInlineTip>
                  )}
                  {runningSurfaceUnsupported ? (
                    <MakoInlineTip tone="warning">
                      {runtimeInactiveReason === "offscreen-x11-window"
                        ? t(
                            "SCALING_RUNTIME_OFFSCREEN",
                            "The game is rendering offscreen. Scaling and Frame Generation are unavailable. Try another window mode or Proton version.",
                          )
                        : t(
                            "SCALING_RUNTIME_SURFACE_UNSUPPORTED",
                            "This running surface does not support MAKO scaling. Quality Supersampling, Scale Factor, Sharpness, and anti-aliasing are locked until a supported surface is detected. Frame Generation remains available.",
                          )}
                    </MakoInlineTip>
                  ) : (
                    <MakoInlineTip tone="info">
                      <span style={{ whiteSpace: "pre-line" }}>
                        {t(
                          "SCALING_METHOD_COMPARISON_TIP",
                          "How scaling works:\n1. In Steam, set Game Resolution to your display's maximum resolution (Steam Deck: 1280 × 800; Steam Machine: 3840 × 2160).\n2. In the game, choose a lower resolution, such as 480p, 720p, or more.\n3. Set Scale Factor to enlarge the image. 2x targets twice the input width and height (640×360 → 1280×720).\n\nReducing the resolution of the game and scaling it back can substantially increase performance, with an image-quality trade-off.",
                        )}
                      </span>
                    </MakoInlineTip>
                  )}
                  <ModelWarning family="scaling" warning={modelWarning} />
                </>
              }
              childrenLayout="below"
              childrenContainerWidth="max"
            >
              <Dropdown
                menuLabel={t("SCALING_METHOD", "Scaling Method")}
                rgOptions={scalingMethodOptions}
                selectedOption={effectiveScalingMethod}
                disabled={disabled || config.ultra_performance}
                onChange={(option) =>
                  onConfigChange(SCALING_METHOD, String(option.data))
                }
              />
            </Field>
          </PanelSectionRow>

          <PanelSectionRow>
            <div
              className={unavailableControlClassName}
              style={{ width: "100%" }}
            >
              <ToggleField
                label={t("SCALING_SUPERSAMPLING", "Quality Supersampling")}
                description={
                  <>
                    <div>
                      {t(
                        "SCALING_SUPERSAMPLING_DESC",
                        "Allows exceeding a Gamescope output limit for higher-quality downsampling, increasing GPU and memory use. Does not change scaling on other desktop surfaces.",
                      )}
                    </div>
                    {config.scaling_supersampling && (
                      <MakoInlineTip tone="warning">
                        {t(
                          "SCALING_SUPERSAMPLING_WARNING",
                          "With Supersampling on, MAKO may exceed an applicable Gamescope output limit for sharper downsampling.",
                        )}
                      </MakoInlineTip>
                    )}
                  </>
                }
                checked={config.scaling_supersampling}
                disabled={disabled || runningSurfaceUnsupported}
                onChange={(value) =>
                  onConfigChange(SCALING_SUPERSAMPLING, value)
                }
              />
            </div>
          </PanelSectionRow>

          <PanelSectionRow>
            <SliderField
              label={`${t("SCALING_FACTOR", "Scale Factor")} (${displayedFactor.toFixed(1)}x${factorLimited ? ` ${t("SCALING_FACTOR_LIMIT_SUFFIX", "display limit")}` : ""})`}
              description={
                <>
                  <span style={{ display: "block", paddingTop: "3px" }}>
                    {t(
                      "SCALING_FACTOR_DESC",
                      "2x targets twice the game's render width and height (640×360 → 1280×720). With fixed output, MAKO requests a smaller game image. If the game sets window size, lower its resolution in-game first; MAKO enlarges output instead, within display and GPU limits.",
                    )}
                  </span>
                  {factorLimited && (
                    <MakoInlineTip tone="info">
                      {factorHasNoHeadroom
                        ? t(
                            "SCALING_FACTOR_NO_HEADROOM",
                            "This input already fills the display target. Try Windowed mode, lower the in-game resolution, or enable Quality Supersampling.",
                          )
                        : t(
                            "SCALING_FACTOR_DEVICE_LIMIT",
                            "Current display limit: {factor}x. Your saved {saved}x value is preserved; enable Quality Supersampling to use it.",
                            {
                              factor: factorMaximum.toFixed(1),
                              saved: config.scaling_factor.toFixed(1),
                            },
                          )}
                    </MakoInlineTip>
                  )}
                </>
              }
              value={displayedFactor}
              min={SCALING_FACTOR_MIN}
              max={factorMaximum}
              step={0.1}
              validValues="steps"
              minimumDpadGranularity={0.1}
              notchCount={
                factorHasNoHeadroom
                  ? 3
                  : Math.round((factorMaximum - SCALING_FACTOR_MIN) / 0.1) + 1
              }
              notchTicksVisible
              className={unavailableControlClassName}
              disabled={
                disabled || runningSurfaceUnsupported || factorHasNoHeadroom
              }
              onChange={(value) =>
                onConfigChange(SCALING_FACTOR, Number(value.toFixed(1)))
              }
            />
          </PanelSectionRow>

          {scalerActive && (
            <MakoRevealed>
              <PanelSectionRow>
                <SliderField
                  label={`${t("SCALING_SHARPNESS", "Scaling Sharpness")} (${Math.round(config.scaling_sharpness * 100)}%)`}
                  description={t(
                    "SCALING_SHARPNESS_DESC",
                    "MAKO: 0–100% of its 3x sharpening baseline. Cross12: 0–100% of its fused sharpening strength. LS1: one of five learned sharpness variants.",
                  )}
                  value={config.scaling_sharpness}
                  min={SCALING_SHARPNESS_MIN}
                  max={SCALING_SHARPNESS_MAX}
                  step={0.01}
                  className={unavailableControlClassName}
                  disabled={disabled || runningSurfaceUnsupported}
                  bottomSeparator="none"
                  onChange={(value) =>
                    onConfigChange(SCALING_SHARPNESS, Number(value.toFixed(2)))
                  }
                />
              </PanelSectionRow>
            </MakoRevealed>
          )}

          {effectiveScalingMethod === SCALING_METHOD_MAKO && (
            <MakoRevealed>
              <PanelSectionRow>
                <div
                  className={unavailableControlClassName}
                  style={{ width: "100%" }}
                >
                  <ToggleField
                    label={t(
                      "SCALING_ANTI_ALIASING",
                      "Anti-Alias Before Scaling",
                    )}
                    description={t(
                      "SCALING_ANTI_ALIASING_DESC",
                      "Smooths jagged edges with SMAA at the game's resolution, then MAKO Scaler upscales the result. This costs less than Shaders anti-aliasing, which works on the upscaled output; use one or the other. HDR output scales without it.",
                    )}
                    checked={config.scaling_anti_aliasing}
                    disabled={disabled || runningSurfaceUnsupported}
                    bottomSeparator="none"
                    onChange={(value) =>
                      onConfigChange(SCALING_ANTI_ALIASING, value)
                    }
                  />
                </div>
              </PanelSectionRow>
            </MakoRevealed>
          )}
        </>
      )}
    </>
  );
}
