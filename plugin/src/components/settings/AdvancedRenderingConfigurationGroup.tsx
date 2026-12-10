import {
  Dropdown,
  Field,
  PanelSectionRow,
  SliderField,
  ToggleField,
} from "@decky/ui";
import {
  ADAPTIVE_MINIMUM_BASE_FPS,
  ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_AUTO,
  type AdaptiveFractionalRealFramePriority,
  BASE_FPS_CAP_MIN,
  BASE_FPS_CAP_UI_MAX,
  DISABLE_MAKO,
  FRAME_GENERATION_REFRESH_THRESHOLD,
  FRAME_GENERATION_REFRESH_THRESHOLD_MAX,
  FRAME_GENERATION_REFRESH_THRESHOLD_PRESET,
  FRAME_GENERATION_REFRESH_THRESHOLD_UI_MIN,
  OVERLAY,
  OVERLAY_OPACITY,
  OVERLAY_OPACITY_MAX,
  OVERLAY_OPACITY_MIN,
  OVERLAY_OPACITY_STEP,
  OVERLAY_STYLE,
  OVERLAY_STYLE_RECTANGLE,
  OVERLAY_STYLE_BAR,
  OVERLAY_STYLE_FPS_ONLY,
  OVERLAY_BAR_POSITION,
  OVERLAY_BAR_POSITION_TOP,
  OVERLAY_BAR_POSITION_BOTTOM,
  OVERLAY_POSITION,
  OVERLAY_POSITION_BOTTOM_CENTER,
  OVERLAY_POSITION_BOTTOM_LEFT,
  OVERLAY_POSITION_BOTTOM_RIGHT,
  OVERLAY_POSITION_CENTER,
  OVERLAY_POSITION_TOP_CENTER,
  OVERLAY_POSITION_TOP_LEFT,
  OVERLAY_POSITION_TOP_RIGHT,
  OVERLAY_SIZE,
  OVERLAY_SIZE_LARGE,
  OVERLAY_SIZE_MEDIUM,
  OVERLAY_SIZE_SMALL,
} from "../../config/configSchema";
import {
  fractionalRealFramePriorityCap,
  isFractionalAdaptivePresetEnabled,
} from "../../config/fractionalAdaptivePreset";
import {
  gameFpsLimitChanges,
  partitionedRefreshHz,
} from "../../config/frameGenerationType";
import t from "../../i18n/i18n";
import { MakoRevealed, MakoSettingRelationship } from "../MakoUi";
import type { ConfigurationUpdateGroupProps } from "./types";
import { CollapseControl } from "./CollapseControl";

export function AdvancedRenderingConfigurationGroup({
  config,
  onConfigChange,
  onConfigUpdate,
  collapsed,
  onToggle,
  displayRefreshHz = null,
}: ConfigurationUpdateGroupProps & {
  /** The display refresh the running game's Renderer reports, for Partitioned's multiplier. */
  displayRefreshHz?: number | null;
}) {
  const steadyBaseFpsCap = Math.max(
    ADAPTIVE_MINIMUM_BASE_FPS,
    config.target_fps / 2,
  );
  const steadyBaseFpsCapLabel = Number.isInteger(steadyBaseFpsCap)
    ? steadyBaseFpsCap.toFixed(0)
    : steadyBaseFpsCap.toFixed(1);
  const fractionalPriority = (config.adaptive_fractional_real_frame_priority ??
    ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_AUTO) as AdaptiveFractionalRealFramePriority;
  const fractionalPriorityCap = fractionalRealFramePriorityCap(
    config.target_fps,
    fractionalPriority,
  );
  const fractionalPriorityCapLabel =
    fractionalPriorityCap === undefined
      ? undefined
      : Number.isInteger(fractionalPriorityCap)
        ? fractionalPriorityCap.toFixed(0)
        : fractionalPriorityCap.toFixed(1);
  const fractionalPriorityOwnsCap =
    isFractionalAdaptivePresetEnabled(config) &&
    fractionalPriorityCapLabel !== undefined;
  const bar = config.overlay_style === OVERLAY_STYLE_BAR;
  const overlayStyleOptions = [
    { data: OVERLAY_STYLE_RECTANGLE, label: t("OVERLAY_STYLE_RECTANGLE", "Rectangle") },
    { data: OVERLAY_STYLE_BAR, label: t("OVERLAY_STYLE_BAR", "Horizontal Bar") },
    { data: OVERLAY_STYLE_FPS_ONLY, label: t("OVERLAY_STYLE_FPS_ONLY", "FPS only") },
  ];
  const barPositionOptions = [
    { data: OVERLAY_BAR_POSITION_TOP, label: t("OVERLAY_BAR_POSITION_TOP", "Top") },
    { data: OVERLAY_BAR_POSITION_BOTTOM, label: t("OVERLAY_BAR_POSITION_BOTTOM", "Bottom") },
  ];
  const overlayPositionOptions = [
    {
      data: OVERLAY_POSITION_TOP_LEFT,
      label: t("OVERLAY_POSITION_TOP_LEFT", "Top Left"),
    },
    {
      data: OVERLAY_POSITION_TOP_CENTER,
      label: t("OVERLAY_POSITION_TOP_CENTER", "Top Center"),
    },
    {
      data: OVERLAY_POSITION_TOP_RIGHT,
      label: t("OVERLAY_POSITION_TOP_RIGHT", "Top Right"),
    },
    {
      data: OVERLAY_POSITION_CENTER,
      label: t("OVERLAY_POSITION_CENTER", "Center"),
    },
    {
      data: OVERLAY_POSITION_BOTTOM_LEFT,
      label: t("OVERLAY_POSITION_BOTTOM_LEFT", "Bottom Left"),
    },
    {
      data: OVERLAY_POSITION_BOTTOM_CENTER,
      label: t("OVERLAY_POSITION_BOTTOM_CENTER", "Bottom Center"),
    },
    {
      data: OVERLAY_POSITION_BOTTOM_RIGHT,
      label: t("OVERLAY_POSITION_BOTTOM_RIGHT", "Bottom Right"),
    },
  ];
  const overlaySizeOptions = [
    { data: OVERLAY_SIZE_SMALL, label: t("OVERLAY_SIZE_SMALL", "Small") },
    { data: OVERLAY_SIZE_MEDIUM, label: t("OVERLAY_SIZE_MEDIUM", "Medium") },
    { data: OVERLAY_SIZE_LARGE, label: t("OVERLAY_SIZE_LARGE", "Large") },
  ];

  return (
    <>
      {onToggle && (
        <CollapseControl
          containerClassName="MAKO_ConfigCollapseButton_Container"
          collapsed={collapsed}
          onToggle={onToggle}
        />
      )}

      {!collapsed && (
        <>
          {/* The Renderer applies the limit only with Frame Generation loaded. */}
          {config.frame_generation_provisioned !== false && (
            <PanelSectionRow>
              <SliderField
                label={`${t("CONFIG_BASE_FPS_CAP", "Game FPS Limit")}${config.base_fps_cap > 0 ? ` (${config.base_fps_cap} FPS)` : ` (${t("CONFIG_BASE_FPS_CAP_OFF", "Off")})`}`}
                description={
                  <>
                    <div>
                      {t(
                        "CONFIG_BASE_FPS_CAP_DESC",
                        "Limits the game's real FPS. Fixed multiplies it; Fractional Adaptive fills the rest of Target FPS with generated frames, e.g. 70 real + 30 generated at a 100 target. Works with DirectX, OpenGL through Zink, and Vulkan.",
                      )}
                    </div>
                    {config.adaptive && config.adaptive_auto_base_fps_cap ? (
                      <MakoSettingRelationship>
                        {t(
                          "CONFIG_BASE_FPS_CAP_STEADY_RELATION",
                          "Controlled by Steady Base Cap ({fps} FPS). Your manual value remains saved.",
                          { fps: steadyBaseFpsCapLabel },
                        )}
                      </MakoSettingRelationship>
                    ) : fractionalPriorityOwnsCap ? (
                      <MakoSettingRelationship>
                        {t(
                          "CONFIG_BASE_FPS_CAP_FRACTIONAL_PRIORITY_RELATION",
                          "Controlled by Real Frame Priority ({fps} FPS). Your manual value remains saved.",
                          { fps: fractionalPriorityCapLabel },
                        )}
                      </MakoSettingRelationship>
                    ) : config.dynamic_cadence_recovery ? (
                      <MakoSettingRelationship>
                        {t(
                          "CONFIG_BASE_FPS_CAP_RECOVERY_RELATION",
                          "Changing this limit turns Dynamic Cadence Recovery off.",
                        )}
                      </MakoSettingRelationship>
                    ) : null}
                  </>
                }
                value={config.base_fps_cap}
                min={BASE_FPS_CAP_MIN}
                max={BASE_FPS_CAP_UI_MAX}
                step={1}
                disabled={
                  !config.frame_generation_enabled ||
                  (config.adaptive && config.adaptive_auto_base_fps_cap) ||
                  fractionalPriorityOwnsCap
                }
                onChange={(value) =>
                  onConfigUpdate(
                    gameFpsLimitChanges(
                      value,
                      config,
                      partitionedRefreshHz(displayRefreshHz),
                    ),
                  )
                }
              />
            </PanelSectionRow>
          )}

          <PanelSectionRow>
            <ToggleField
              label={t("CONFIG_MAKO_OVERLAY", "MAKO Overlay")}
              description={t(
                "CONFIG_MAKO_OVERLAY_DESC",
                "Shows live FPS, frame times, Frame Generation, Scaling, Shaders and GPU details in game to help tune MAKO. Applies live.",
              )}
              checked={config.overlay}
              onChange={(value) => onConfigChange(OVERLAY, value)}
            />
          </PanelSectionRow>

          {config.overlay && (
            <MakoRevealed>
              <PanelSectionRow>
                <Field
                  label={t("CONFIG_OVERLAY_STYLE", "Overlay Style")}
                  description={t(
                    "CONFIG_OVERLAY_STYLE_DESC",
                    "Choose a full panel, a horizontal bar or just the total FPS.",
                  )}
                  childrenLayout="below"
                  childrenContainerWidth="max"
                >
                  <Dropdown
                    selectedOption={config.overlay_style}
                    rgOptions={overlayStyleOptions}
                    onChange={(option) =>
                      onConfigChange(OVERLAY_STYLE, String(option.data))
                    }
                  />
                </Field>
              </PanelSectionRow>

              <PanelSectionRow>
                <Field
                  label={t("CONFIG_OVERLAY_POSITION", "Overlay Position")}
                  description={t(
                    "CONFIG_OVERLAY_POSITION_DESC",
                    "Where the MAKO Overlay appears on screen.",
                  )}
                  childrenLayout="below"
                  childrenContainerWidth="max"
                >
                  <Dropdown
                    selectedOption={
                      bar ? config.overlay_bar_position : config.overlay_position
                    }
                    rgOptions={bar ? barPositionOptions : overlayPositionOptions}
                    onChange={(option) =>
                      onConfigChange(
                        bar ? OVERLAY_BAR_POSITION : OVERLAY_POSITION,
                        String(option.data),
                      )
                    }
                  />
                </Field>
              </PanelSectionRow>

              <PanelSectionRow>
                <Field
                  label={t("CONFIG_OVERLAY_SIZE", "Overlay Size")}
                  description={t(
                    "CONFIG_OVERLAY_SIZE_DESC",
                    "Medium and Small are about 25% and 50% smaller than Large.",
                  )}
                  childrenLayout="below"
                  childrenContainerWidth="max"
                >
                  <Dropdown
                    selectedOption={config.overlay_size}
                    rgOptions={overlaySizeOptions}
                    onChange={(option) =>
                      onConfigChange(OVERLAY_SIZE, String(option.data))
                    }
                  />
                </Field>
              </PanelSectionRow>

              <PanelSectionRow>
                <SliderField
                  label={`${t("CONFIG_OVERLAY_OPACITY", "Overlay Opacity")} (${config.overlay_opacity}%)`}
                  description={t(
                    "CONFIG_OVERLAY_OPACITY_DESC",
                    "Adjusts the opacity of the background, text and frame graph together.",
                  )}
                  value={config.overlay_opacity}
                  min={OVERLAY_OPACITY_MIN}
                  max={OVERLAY_OPACITY_MAX}
                  step={OVERLAY_OPACITY_STEP}
                  onChange={(value) => onConfigChange(OVERLAY_OPACITY, value)}
                />
              </PanelSectionRow>
            </MakoRevealed>
          )}

          <PanelSectionRow>
            <ToggleField
              label={t(
                "CONFIG_DISABLE_MAKO_NEXT_LAUNCH",
                "Disable MAKO Renderer on Next Launch",
              )}
              description={t(
                "CONFIG_DISABLE_MAKO_NEXT_LAUNCH_DESC",
                "For troubleshooting: skips MAKO Renderer on the next launch. Use Frame Generation above to toggle synthesis.",
              )}
              checked={config.disable_mako}
              onChange={(value) => onConfigChange(DISABLE_MAKO, value)}
            />
          </PanelSectionRow>

          <PanelSectionRow>
            <ToggleField
              label={t(
                "CONFIG_FRAME_GENERATION_REFRESH_GUARD",
                "Auto-disable Frame Generation by Refresh Rate",
              )}
              description={t(
                "CONFIG_FRAME_GENERATION_REFRESH_GUARD_DESC",
                "Pauses generation at or below the chosen refresh rate; resumes above it. Uses Gamescope's rate in Gaming Mode, or the game window's display rate for X11 games in Desktop Mode.",
              )}
              bottomSeparator={
                config.frame_generation_refresh_threshold > 0
                  ? undefined
                  : "none"
              }
              checked={config.frame_generation_refresh_threshold > 0}
              onChange={(value) =>
                onConfigChange(
                  FRAME_GENERATION_REFRESH_THRESHOLD,
                  value ? FRAME_GENERATION_REFRESH_THRESHOLD_PRESET : 0,
                )
              }
            />
          </PanelSectionRow>

          {config.frame_generation_refresh_threshold > 0 && (
            <MakoRevealed>
              <PanelSectionRow>
                <SliderField
                  label={`${t(
                    "CONFIG_FRAME_GENERATION_REFRESH_THRESHOLD",
                    "Refresh Rate Threshold",
                  )} (${config.frame_generation_refresh_threshold} Hz)`}
                  description={t(
                    "CONFIG_FRAME_GENERATION_REFRESH_THRESHOLD_DESC",
                    "Choose the highest refresh rate where frame generation should remain paused.",
                  )}
                  value={config.frame_generation_refresh_threshold}
                  min={FRAME_GENERATION_REFRESH_THRESHOLD_UI_MIN}
                  max={FRAME_GENERATION_REFRESH_THRESHOLD_MAX}
                  step={1}
                  onChange={(value) =>
                    onConfigChange(FRAME_GENERATION_REFRESH_THRESHOLD, value)
                  }
                />
              </PanelSectionRow>
            </MakoRevealed>
          )}
        </>
      )}
    </>
  );
}
