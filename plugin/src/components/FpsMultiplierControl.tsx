import type { ConfigurationEditorProps } from "./settings/types";
import type { ModelFamilyWarning } from "../hooks/useModelWarnings";
import { ModelWarning } from "./ModelWarning";
import {
  Dropdown,
  Field,
  PanelSectionRow,
  SliderField,
  ToggleField,
} from "@decky/ui";
import {
  useContext,
  useLayoutEffect,
  useRef,
  type ComponentProps,
  type ComponentType,
  type Ref,
} from "react";
import {
  ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_AUTO,
  ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_HIGH,
  ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_LOW,
  ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_MEDIUM,
  ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VERY_HIGH,
  ADAPTIVE_MINIMUM_BASE_FPS,
  ADAPTIVE_STABLE_CADENCE,
  ADAPTIVE_TARGET_REFRESH_RATE,
  type AdaptiveFractionalRealFramePriority,
  FRAME_GENERATION_ENABLED,
  MAKO_FG_MODE,
  FG_CAMERA_INPUT,
  FG_MOVEMENT_INPUT,
  FG_MOTION_BOOST,
  FRAME_GENERATION_PROVISIONED,
  GAMESCOPE_VRR_MODE,
  getDefaults,
  TARGET_FPS,
  TARGET_FPS_UI_MAX,
  TARGET_FPS_MIN,
} from "../config/configSchema";
import {
  fractionalAdaptivePresetChanges,
  fractionalRealFramePriorityCap,
  fractionalRealFramePriorityChanges,
  isFractionalAdaptivePresetEnabled,
  steadyBaseCapChanges,
} from "../config/fractionalAdaptivePreset";
import {
  FRAME_GENERATION_TYPES,
  frameGenerationType,
  frameGenerationTypeChanges,
  partitionedEffectiveRealFps,
  partitionedOutputFps,
  partitionedRatio,
  partitionedRefreshHz,
  partitionedSlider,
  partitionedSliderChanges,
  partitionedSplit,
  type FrameGenerationType,
} from "../config/frameGenerationType";
import {
  frameGenerationModelChoice,
  frameGenerationModelChoiceChanges,
  frameGenerationModelChoices,
  frameGenerationModelLabel,
  type FrameGenerationModelChoice,
} from "../config/frameGenerationModelChoice";
import {
  effectiveMakoFgMode,
  makoFgModeChoices,
  makoFgModeLabel,
  type MakoFgMode,
} from "../config/makoFgMode";
import {
  FG_CAMERA_INPUT_CHOICES,
  FG_MOVEMENT_INPUT_CHOICES,
  FG_MOTION_BOOST_CHOICES,
  effectiveFgMotionBoost,
  fgMotionBoostLabel,
  effectiveFgCameraInput,
  effectiveFgMovementInput,
  fgInputLabel,
} from "../config/fgInput";
import t from "../i18n/i18n";
import { MakoRestartLabel, MakoRevealed, MakoSettingRelationship } from "./MakoUi";
import { InfoHiddenContext, MakoInfo } from "./MakoInfo";
import { PartitionedSplitBar } from "./PartitionedSplitBar";

const DEFAULT_CONFIGURATION = getDefaults();
const GENERATION_MULTIPLIER_CHOICES = [0, 2, 3, 4, 5] as const;
const GENERATION_MULTIPLIER_SLIDER_MAX =
  GENERATION_MULTIPLIER_CHOICES.length - 1;
const GENERATION_MULTIPLIER_FOCUS_SELECTOR =
  "[role='slider'], [role='button'], button, input, select, [tabindex]:not([tabindex='-1'])";

type GenerationSlider = "adaptive" | "fixed" | "boost";

interface SteamSliderNavigationHandle {
  BFocusWithin(): boolean;
  ChildTakeFocus(): boolean;
  TakeFocus(): boolean;
}

type SteamSliderFieldProps = ComponentProps<typeof SliderField> & {
  navRef?: Ref<SteamSliderNavigationHandle>;
};

// Steam supports navRef here even though Decky's SliderField type omits it.
const SteamSliderField = SliderField as ComponentType<SteamSliderFieldProps>;

function multiplierSliderPosition(multiplier: number): number {
  const position = GENERATION_MULTIPLIER_CHOICES.findIndex(
    (choice) => choice === multiplier,
  );
  return position >= 0 ? position : 1;
}

function multiplierAtSliderPosition(position: number): number | undefined {
  if (
    !Number.isInteger(position) ||
    position < 0 ||
    position > GENERATION_MULTIPLIER_SLIDER_MAX
  ) {
    return undefined;
  }
  return GENERATION_MULTIPLIER_CHOICES[position];
}

function frameGenerationTypeLabel(type: FrameGenerationType): string {
  switch (type) {
    case "fixed":
      return t("FRAME_GENERATION_TYPE_FIXED", "Fixed");
    case "partitioned":
      return t("FRAME_GENERATION_TYPE_PARTITIONED", "Partitioned");
    case "adaptive":
      return t("FRAME_GENERATION_TYPE_ADAPTIVE", "Adaptive");
  }
}

export function FpsMultiplierControl({
  modelWarning = null,
  displayRefreshHz = null,
  partitionedOutputLimitFps = null,
  config,
  onConfigChange,
  onConfigUpdate,
}: ConfigurationEditorProps & {
  modelWarning?: ModelFamilyWarning | null;
  /** The game's refresh, or Steam's active display mode before the Renderer reports one. */
  displayRefreshHz?: number | null;
  partitionedOutputLimitFps?: number | null;
}) {
  const pendingSliderFocus = useRef<{
    mode: GenerationSlider;
    ownerDocument: Document;
  }>();
  const adaptiveMultiplierNavigation =
    useRef<SteamSliderNavigationHandle>(null);
  const fixedMultiplierNavigation = useRef<SteamSliderNavigationHandle>(null);
  const boostNavigation = useRef<SteamSliderNavigationHandle>(null);
  const navigationFor = (mode: GenerationSlider) => {
    if (mode === "boost") return boostNavigation.current;
    return mode === "adaptive"
      ? adaptiveMultiplierNavigation.current
      : fixedMultiplierNavigation.current;
  };
  const motionBoost = effectiveFgMotionBoost(config.fg_motion_boost);
  const boostEnabled = motionBoost !== "off";
  const targetFps = config.target_fps;
  const adaptiveMaxMultiplier =
    config.adaptive_max_multiplier ??
    DEFAULT_CONFIGURATION.adaptive_max_multiplier;
  const frameGenerationEnabled =
    config.frame_generation_enabled ??
    DEFAULT_CONFIGURATION.frame_generation_enabled;
  const frameGenerationProvisioned =
    config.frame_generation_provisioned ??
    DEFAULT_CONFIGURATION.frame_generation_provisioned;
  const fixedMultiplier = config.multiplier ?? DEFAULT_CONFIGURATION.multiplier;
  const automaticBaseFpsCap = Math.max(
    ADAPTIVE_MINIMUM_BASE_FPS,
    targetFps / 2,
  );
  const automaticBaseFpsCapLabel = Number.isInteger(automaticBaseFpsCap)
    ? automaticBaseFpsCap.toFixed(0)
    : automaticBaseFpsCap.toFixed(1);
  const fractionalAdaptive = isFractionalAdaptivePresetEnabled(config);
  const generationType = frameGenerationType(config);
  // Hide info removes descriptions, but Partitioned's split bar is live state and stays.
  const infoHidden = useContext(InfoHiddenContext);
  const partitionedRefresh = partitionedRefreshHz(displayRefreshHz);
  const outputFps = partitionedOutputFps(partitionedRefresh, partitionedOutputLimitFps);
  const partitionedLimit = config.base_fps_cap ?? 0;
  const realFps = partitionedEffectiveRealFps(config);
  const partitionedLimitLower =
    realFps < (config.partitioned_real_fps ?? 0) && realFps < outputFps;
  // A temporary output cap can leave zero generated frames without the
  // user having paused generation. Show the resulting real-only split.
  const partitionedPaused =
    !frameGenerationEnabled || realFps >= partitionedRefresh;
  const partitionedActiveSplit = partitionedSplit(realFps, fixedMultiplier, outputFps);
  const realFpsSlider = partitionedSlider(outputFps, partitionedLimit);
  const fractionalPriority = (config.adaptive_fractional_real_frame_priority ??
    ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_AUTO) as AdaptiveFractionalRealFramePriority;
  const fractionalPriorityCap = fractionalRealFramePriorityCap(
    targetFps,
    fractionalPriority,
  );
  const fractionalPriorityCapLabel =
    fractionalPriorityCap === undefined
      ? undefined
      : Number.isInteger(fractionalPriorityCap)
        ? fractionalPriorityCap.toFixed(0)
        : fractionalPriorityCap.toFixed(1);
  const fractionalGeneratedFps =
    fractionalPriorityCap === undefined
      ? undefined
      : targetFps - fractionalPriorityCap;
  const fractionalGeneratedFpsLabel =
    fractionalGeneratedFps === undefined
      ? undefined
      : Number.isInteger(fractionalGeneratedFps)
        ? fractionalGeneratedFps.toFixed(0)
        : fractionalGeneratedFps.toFixed(1);
  const fractionalPriorityOptions = [
    {
      data: ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_AUTO,
      label: t("ADAPTIVE_REAL_FRAME_PRIORITY_AUTO", "Automatic"),
    },
    ...(
      [
        [
          ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_LOW,
          t("ADAPTIVE_REAL_FRAME_PRIORITY_LOW", "Low"),
        ],
        [
          ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_MEDIUM,
          t("ADAPTIVE_REAL_FRAME_PRIORITY_MEDIUM", "Medium"),
        ],
        [
          ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_HIGH,
          t("ADAPTIVE_REAL_FRAME_PRIORITY_HIGH", "High"),
        ],
        [
          ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VERY_HIGH,
          t("ADAPTIVE_REAL_FRAME_PRIORITY_VERY_HIGH", "Very High"),
        ],
      ] as const
    ).map(([data, priority]) => {
      const cap = fractionalRealFramePriorityCap(targetFps, data)!;
      return {
        data,
        label: t(
          "ADAPTIVE_REAL_FRAME_PRIORITY_OPTION",
          "{priority} — up to {cap} real FPS ({percent}% of target)",
          {
            priority,
            cap: Number(cap.toFixed(1)),
            percent: Math.round((cap / targetFps) * 100),
          },
        ),
      };
    }),
  ];
  const fractionalPriorityRatio =
    fractionalPriority === ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_LOW
      ? { real: 3, generated: 2 }
      : fractionalPriority === ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_MEDIUM
        ? { real: 2, generated: 1 }
        : fractionalPriority === ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_HIGH
          ? { real: 3, generated: 1 }
          : fractionalPriority ===
              ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VERY_HIGH
            ? { real: 4, generated: 1 }
            : undefined;

  useLayoutEffect(() => {
    const pending = pendingSliderFocus.current;
    if (!pending) return;
    const navigation = navigationFor(pending.mode);
    if (navigation?.ChildTakeFocus() || navigation?.TakeFocus()) {
      pendingSliderFocus.current = undefined;
      return;
    }
    const container = pending.ownerDocument.querySelector<HTMLElement>(
      `.Mako_GenerationSlider--${pending.mode}`,
    );
    const target = container?.matches(GENERATION_MULTIPLIER_FOCUS_SELECTOR)
      ? container
      : container?.querySelector<HTMLElement>(
          GENERATION_MULTIPLIER_FOCUS_SELECTOR,
        );
    target?.focus({ preventScroll: true });
    pendingSliderFocus.current = undefined;
  }, [frameGenerationEnabled, boostEnabled]);

  const retainSliderFocus = (
    mode: GenerationSlider,
    nextEnabled: boolean,
  ) => {
    // Remount Steam's slider at zero so D-pad right can leave Off.
    if (nextEnabled === (mode === "boost" ? boostEnabled : frameGenerationEnabled)) return;
    const navigation = navigationFor(mode);
    const activeElement = document.activeElement as HTMLElement | null;
    const container = activeElement?.closest(
      `.Mako_GenerationSlider--${mode}`,
    );
    if (navigation?.BFocusWithin() || (container && activeElement)) {
      pendingSliderFocus.current = {
        mode,
        ownerDocument: activeElement?.ownerDocument ?? document,
      };
    }
  };

  return (
    <>
      <PanelSectionRow>
        <ToggleField
          label={
            <MakoRestartLabel
              label={t(
                "FRAME_GENERATION_PROVISIONED",
                "Enable Frame-gen (Restart)",
              )}
            />
          }
          description={t(
            "FRAME_GENERATION_PROVISIONED_DESC",
            "Enable before launch to load Frame Generation; turn off for Scaling or Shaders only.",
          )}
          checked={frameGenerationProvisioned}
          bottomSeparator={frameGenerationProvisioned ? undefined : "none"}
          onChange={(value) =>
            onConfigChange(FRAME_GENERATION_PROVISIONED, value)
          }
        />
      </PanelSectionRow>

      {frameGenerationProvisioned && (
        <>
          <PanelSectionRow>
            <Field
              label={
                <MakoRestartLabel
                  label={t(
                    "CONFIG_FG_MODEL",
                    "Frame Generation Model (Restart)",
                  )}
                />
              }
              description={
                <>
                  <MakoInfo>
                    {t(
                      "CONFIG_FG_MODEL_DESC",
                      "MAKO FG installs alongside MAKO Renderer and needs no Lossless Scaling. LSFG Quality and LSFG Performance need Lossless Scaling and switch live; Performance is lighter but ghosts more. Changing to or from MAKO FG needs a restart.",
                    )}
                  </MakoInfo>
                  <ModelWarning
                    family="frame-generation"
                    warning={modelWarning}
                  />
                </>
              }
              childrenLayout="below"
              childrenContainerWidth="max"
            >
              <Dropdown
                menuLabel={t(
                  "CONFIG_FG_MODEL",
                  "Frame Generation Model (Restart)",
                )}
                rgOptions={frameGenerationModelChoices(config).map(
                  (choice) => ({
                    data: choice,
                    label: frameGenerationModelLabel(choice),
                  }),
                )}
                selectedOption={frameGenerationModelChoice(config)}
                onChange={(option) =>
                  void onConfigUpdate(
                    frameGenerationModelChoiceChanges(
                      option.data as FrameGenerationModelChoice,
                    ),
                  )
                }
              />
            </Field>
          </PanelSectionRow>
          {config.frame_generation_model === "mako-fg" && (
            <MakoRevealed>
              <PanelSectionRow>
                <Field
                  label={t("CONFIG_MAKO_FG_MODE", "MAKO FG Mode")}
                  description={t(
                    "CONFIG_MAKO_FG_MODE_DESC",
                    "How often MAKO FG works out motion. Balanced suits most games. Performance and Extra Performance free more GPU time but can add artifacts. Quality works it out for every frame. Ultra Performance uses at least Performance.",
                  )}
                  childrenLayout="below"
                  childrenContainerWidth="max"
                >
                  <Dropdown
                    rgOptions={makoFgModeChoices(config).map((mode) => ({
                      data: mode,
                      label: makoFgModeLabel(mode),
                    }))}
                    selectedOption={effectiveMakoFgMode(config)}
                    onChange={(option) =>
                      onConfigChange(MAKO_FG_MODE, option.data as MakoFgMode)
                    }
                  />
                </Field>
              </PanelSectionRow>

              <PanelSectionRow>
                <Field
                  label={
                    <MakoRestartLabel
                      label={t("CONFIG_FG_MOVEMENT_INPUT", "Movement Control (Optional)")}
                    />
                  }
                  description={t(
                    "CONFIG_FG_MOVEMENT_INPUT_DESC",
                    "Lets Spectral Edge v2 react the moment your character starts, stops or changes direction, for 2 to 6% more GPU time: less ghosting and smearing after sudden moves. Pick the stick or keys that move your character. The game still gets every input.",
                  )}
                  childrenLayout="below"
                  childrenContainerWidth="max"
                >
                  <Dropdown
                    rgOptions={FG_MOVEMENT_INPUT_CHOICES.map((value) => ({
                      data: value,
                      label: fgInputLabel(value),
                    }))}
                    selectedOption={effectiveFgMovementInput(
                      config.fg_movement_input,
                    )}
                    onChange={(option) =>
                      onConfigChange(FG_MOVEMENT_INPUT, option.data as string)
                    }
                  />
                </Field>
              </PanelSectionRow>

              <PanelSectionRow>
                <Field
                  label={
                    <MakoRestartLabel
                      label={t("CONFIG_FG_CAMERA_INPUT", "Camera Control (Optional)")}
                    />
                  }
                  description={t(
                    "CONFIG_FG_CAMERA_INPUT_DESC",
                    "Lets Spectral Edge v2 react the moment you start, stop or turn the camera, for 2 to 6% more GPU time: up to 30% less ghosting on characters when the camera reverses, and cleaner screen edges. Pick the stick or mouse that turns the camera. The game still gets every input.",
                  )}
                  childrenLayout="below"
                  childrenContainerWidth="max"
                >
                  <Dropdown
                    rgOptions={FG_CAMERA_INPUT_CHOICES.map((value) => ({
                      data: value,
                      label: fgInputLabel(value),
                    }))}
                    selectedOption={effectiveFgCameraInput(config.fg_camera_input)}
                    onChange={(option) =>
                      onConfigChange(FG_CAMERA_INPUT, option.data as string)
                    }
                  />
                </Field>
              </PanelSectionRow>

              <PanelSectionRow>
                <SteamSliderField
                  key={boostEnabled ? "boost-on" : "boost-off"}
                  navRef={boostNavigation}
                  className="Mako_GenerationSlider--boost"
                  label={`${t("CONFIG_FG_MOTION_BOOST", "Motion Boost")} (${fgMotionBoostLabel(motionBoost)})`}
                  description={t(
                    "CONFIG_FG_MOTION_BOOST_DESC",
                    "Helps motion look smoother, especially when the game runs below 45 real FPS. Higher levels can soften moving details.",
                  )}
                  value={FG_MOTION_BOOST_CHOICES.indexOf(motionBoost)}
                  min={0}
                  max={FG_MOTION_BOOST_CHOICES.length - 1}
                  step={1}
                  validValues="steps"
                  minimumDpadGranularity={1}
                  notchCount={FG_MOTION_BOOST_CHOICES.length}
                  notchTicksVisible
                  onChange={(position) => {
                    const level = FG_MOTION_BOOST_CHOICES[position];
                    if (level === undefined || level === motionBoost) return;
                    retainSliderFocus("boost", level !== "off");
                    void onConfigChange(FG_MOTION_BOOST, level);
                  }}
                />
              </PanelSectionRow>
            </MakoRevealed>
          )}
          <PanelSectionRow>
            <Field
              label={t("FRAME_GENERATION_TYPE", "Frame Generation Type")}
              description={t(
                "FRAME_GENERATION_TYPE_DESC",
                "Fixed multiplies every real frame. Partitioned keeps the real FPS you choose and generates the rest up to the display refresh rate. Adaptive targets an output FPS; Fractional Adaptive keeps more real frames. Test per game.",
              )}
              childrenLayout="below"
              childrenContainerWidth="max"
            >
              <Dropdown
                menuLabel={t("FRAME_GENERATION_TYPE", "Frame Generation Type")}
                rgOptions={FRAME_GENERATION_TYPES.map((type) => ({
                  data: type,
                  label: frameGenerationTypeLabel(type),
                }))}
                selectedOption={generationType}
                onChange={(option) =>
                  void onConfigUpdate(
                    frameGenerationTypeChanges(
                      option.data as FrameGenerationType,
                      config,
                      partitionedRefresh,
                      outputFps,
                    ),
                  )
                }
              />
            </Field>
          </PanelSectionRow>

          {config.adaptive && (
            <MakoRevealed>
              <PanelSectionRow>
                <ToggleField
                  label={t("FRACTIONAL_ADAPTIVE_PRESET", "Fractional Adaptive")}
                  description={
                    <>
                      <div>
                        {t(
                          "FRACTIONAL_ADAPTIVE_PRESET_DESC",
                          "Mixes generation ratios to reach targets such as 60 real FPS → 90 displayed FPS. It keeps more real frames and may reduce input lag and ghosting, but can feel less smooth in some games.",
                        )}
                      </div>
                      <MakoSettingRelationship>
                        {t(
                          "FRACTIONAL_ADAPTIVE_PRESET_RELATION",
                          "Cannot be combined with Steady Base Cap. Changing it also turns Dynamic Cadence Recovery off.",
                        )}
                      </MakoSettingRelationship>
                    </>
                  }
                  checked={fractionalAdaptive}
                  onChange={(value) =>
                    onConfigUpdate(fractionalAdaptivePresetChanges(value))
                  }
                />
              </PanelSectionRow>
              {fractionalAdaptive && (
                <MakoRevealed>
                  <PanelSectionRow>
                    <Field
                      label={t(
                        "ADAPTIVE_REAL_FRAME_PRIORITY",
                        "Real Frame Priority",
                      )}
                      description={
                        <>
                          <div>
                            {t(
                              "ADAPTIVE_REAL_FRAME_PRIORITY_DESC",
                              "The shown FPS values estimate real-frame caps from Target FPS, not rates a game is guaranteed to deliver. Higher priority allows more real frames and may reduce latency and ghosting, but can feel less even.",
                            )}
                          </div>
                          <MakoSettingRelationship>
                            {fractionalPriorityRatio &&
                            fractionalPriorityCapLabel !== undefined &&
                            fractionalGeneratedFpsLabel !== undefined
                              ? t(
                                  "ADAPTIVE_REAL_FRAME_PRIORITY_ACTIVE_RELATION",
                                  "At {target} FPS, expect about {cap} real and {generated_fps} generated FPS ({real}:{generated}). Actual rates vary. This overrides Real FPS Limit.",
                                  {
                                    real: fractionalPriorityRatio.real,
                                    generated: fractionalPriorityRatio.generated,
                                    target: targetFps,
                                    cap: fractionalPriorityCapLabel,
                                    generated_fps: fractionalGeneratedFpsLabel,
                                  },
                                )
                              : t(
                                  "ADAPTIVE_REAL_FRAME_PRIORITY_AUTO_RELATION",
                                  "Automatic keeps Fractional Adaptive's current behavior. Real FPS Limit remains available.",
                                )}
                          </MakoSettingRelationship>
                        </>
                      }
                      childrenLayout="below"
                      childrenContainerWidth="max"
                    >
                      <Dropdown
                        rgOptions={fractionalPriorityOptions}
                        selectedOption={fractionalPriority}
                        onChange={(option) =>
                          onConfigUpdate(
                            fractionalRealFramePriorityChanges(
                              option.data as AdaptiveFractionalRealFramePriority,
                            ),
                          )
                        }
                      />
                    </Field>
                  </PanelSectionRow>
                </MakoRevealed>
              )}
              <PanelSectionRow>
                <SliderField
                  label={`${
                    config.adaptive_target_refresh_rate
                      ? t("ADAPTIVE_FALLBACK_TARGET_FPS", "Fallback Target FPS")
                      : t("ADAPTIVE_TARGET_FPS", "Target FPS")
                  } (${targetFps})`}
                  description={
                    config.adaptive_target_refresh_rate
                      ? t(
                          "ADAPTIVE_FALLBACK_TARGET_FPS_DESC",
                          "Used if refresh detection fails. Turn matching off to edit.",
                        )
                      : t(
                          "ADAPTIVE_TARGET_FPS_DESC",
                          "Desired output FPS. Fractional may mix ratios; Steady Base Cap starts at half the target and can align a validated lower integer ratio.",
                        )
                  }
                  value={targetFps}
                  disabled={config.adaptive_target_refresh_rate ?? false}
                  min={TARGET_FPS_MIN}
                  max={TARGET_FPS_UI_MAX}
                  step={1}
                  onChange={(value) => onConfigChange(TARGET_FPS, value)}
                />
              </PanelSectionRow>
              <PanelSectionRow>
                <ToggleField
                  label={t(
                    "ADAPTIVE_TARGET_REFRESH_RATE",
                    "Match Display Refresh Rate",
                  )}
                  description={t(
                    "ADAPTIVE_TARGET_REFRESH_RATE_DESC",
                    "Matches Target FPS to the current display refresh rate. Updates automatically during play when you switch displays or change refresh rate.",
                  )}
                  checked={config.adaptive_target_refresh_rate ?? false}
                  onChange={(value) =>
                    onConfigChange(ADAPTIVE_TARGET_REFRESH_RATE, value)
                  }
                />
              </PanelSectionRow>
              <PanelSectionRow>
                <ToggleField
                  label={`${t("ADAPTIVE_AUTO_BASE_FPS_CAP", "Steady Base Cap")} (${automaticBaseFpsCapLabel} FPS)`}
                  description={
                    <>
                      <div>
                        {t(
                          "ADAPTIVE_AUTO_BASE_FPS_CAP_DESC",
                          "Default Adaptive mode: starts at half the target; Smooth Cadence can align validated 3x–5x ratios. Usually smoother, with fewer real frames and possible extra lag or ghosting.",
                        )}
                      </div>
                      <MakoSettingRelationship>
                        {t(
                          "ADAPTIVE_AUTO_BASE_FPS_CAP_RELATION",
                          "Overrides Real FPS Limit. Cannot be combined with Fractional Adaptive or Dynamic Cadence Recovery.",
                        )}
                      </MakoSettingRelationship>
                    </>
                  }
                  checked={
                    config.adaptive_auto_base_fps_cap ??
                    DEFAULT_CONFIGURATION.adaptive_auto_base_fps_cap
                  }
                  onChange={(value) =>
                    onConfigUpdate(steadyBaseCapChanges(value))
                  }
                />
              </PanelSectionRow>
              <PanelSectionRow>
                <SteamSliderField
                  key={`adaptive-${frameGenerationEnabled ? "active" : "paused"}`}
                  navRef={adaptiveMultiplierNavigation}
                  className="Mako_GenerationMultiplierSlider Mako_GenerationSlider--adaptive"
                  label={`${t("ADAPTIVE_MAX_MULTIPLIER", "Maximum Adaptive Multiplier")} (${frameGenerationEnabled ? adaptiveMaxMultiplier : 0}x)`}
                  description={
                    <span style={{ display: "block", paddingBottom: "2px" }}>
                      {t(
                        "ADAPTIVE_MAX_MULTIPLIER_DESC",
                        "Use 0x to pause or resume Frame Generation live without unloading its resources. Otherwise this is the interpolation ceiling, not a fixed ratio; Adaptive may use lower or fractional multipliers. Set it only as high as needed to reach Target FPS. Test 2x–5x per game.",
                      )}
                    </span>
                  }
                  value={
                    frameGenerationEnabled
                      ? multiplierSliderPosition(adaptiveMaxMultiplier)
                      : 0
                  }
                  min={0}
                  max={GENERATION_MULTIPLIER_SLIDER_MAX}
                  step={1}
                  validValues="steps"
                  minimumDpadGranularity={1}
                  notchCount={GENERATION_MULTIPLIER_CHOICES.length}
                  notchTicksVisible
                  onChange={(position) => {
                    const value = multiplierAtSliderPosition(position);
                    if (value === 0) {
                      retainSliderFocus("adaptive", false);
                      void onConfigChange(FRAME_GENERATION_ENABLED, false);
                    } else if (value !== undefined) {
                      retainSliderFocus("adaptive", true);
                      void onConfigUpdate({
                        frame_generation_enabled: true,
                        adaptive_max_multiplier: value,
                      });
                    }
                  }}
                />
              </PanelSectionRow>
            </MakoRevealed>
          )}

          {generationType === "fixed" && (
            <MakoRevealed>
              <PanelSectionRow>
                <SteamSliderField
                  key={`fixed-${frameGenerationEnabled ? "active" : "paused"}`}
                  navRef={fixedMultiplierNavigation}
                  className="Mako_GenerationMultiplierSlider Mako_GenerationSlider--fixed"
                  label={`${t("FIXED_MULTIPLIER", "Fixed Multiplier")} (${frameGenerationEnabled ? fixedMultiplier : 0}x)`}
                  description={t(
                    "FIXED_MULTIPLIER_DESC",
                    "2x–5x sets a constant output ratio; 5x costs more and suits high-refresh displays. 0x pauses generation live without unloading resources.",
                  )}
                  value={
                    frameGenerationEnabled
                      ? multiplierSliderPosition(fixedMultiplier)
                      : 0
                  }
                  min={0}
                  max={GENERATION_MULTIPLIER_SLIDER_MAX}
                  step={1}
                  validValues="steps"
                  minimumDpadGranularity={1}
                  notchCount={GENERATION_MULTIPLIER_CHOICES.length}
                  notchTicksVisible
                  onChange={(position) => {
                    const value = multiplierAtSliderPosition(position);
                    if (value === 0) {
                      retainSliderFocus("fixed", false);
                      void onConfigChange(FRAME_GENERATION_ENABLED, false);
                    } else if (value !== undefined) {
                      retainSliderFocus("fixed", true);
                      void onConfigUpdate({
                        frame_generation_enabled: true,
                        multiplier: value,
                      });
                    }
                  }}
                />
              </PanelSectionRow>
            </MakoRevealed>
          )}

          {generationType === "partitioned" && (
            <MakoRevealed>
              <PanelSectionRow>
                <SliderField
                  label={`${t("PARTITIONED_REAL_FPS", "Real FPS")} (${
                    !partitionedPaused
                      ? `${partitionedActiveSplit.real} · ${partitionedRatio(partitionedActiveSplit)}x`
                      : t("PARTITIONED_PAUSED", "Paused")
                  })`}
                  description={
                    <>
                      {!infoHidden && (
                        <div>
                          {t(
                            "PARTITIONED_REAL_FPS_DESC",
                            "Slide left for more generated frames or right for more real frames. The right end pauses generation. Real FPS Limit excludes generated frames. Steam’s limit counts both.",
                          )}
                        </div>
                      )}
                      {!infoHidden && partitionedLimitLower && !partitionedPaused && (
                        <MakoSettingRelationship>
                          {t(
                            "PARTITIONED_LIMIT_RELATION",
                            "Real FPS Limit ({fps} FPS) is lower and applies instead.",
                            { fps: realFps },
                          )}
                        </MakoSettingRelationship>
                      )}
                      <PartitionedSplitBar
                        real={partitionedActiveSplit.real}
                        generated={partitionedActiveSplit.generated}
                        multiplier={partitionedActiveSplit.multiplier}
                        outputFps={outputFps}
                        steamLimited={outputFps < partitionedRefresh}
                        assumedRefresh={displayRefreshHz === null}
                        paused={partitionedPaused}
                        belowText={!infoHidden}
                      />
                    </>
                  }
                  value={realFpsSlider.positionForFps(
                    partitionedPaused ? outputFps : partitionedActiveSplit.real,
                  )}
                  min={1}
                  max={realFpsSlider.pausePosition}
                  step={1}
                  onChange={(position) =>
                    onConfigUpdate(
                      partitionedSliderChanges(
                        realFpsSlider.fpsForPosition(position),
                        partitionedRefresh,
                        partitionedLimit,
                        outputFps,
                      ),
                    )
                  }
                />
              </PanelSectionRow>
            </MakoRevealed>
          )}

          <PanelSectionRow>
            <ToggleField
              label={t("ADAPTIVE_SMOOTH_CADENCE", "Smooth Cadence")}
              description={t(
                "ADAPTIVE_SMOOTH_CADENCE_DESC",
                "Uses validated ordered Gamescope presentation for steadier pacing. Fractional Adaptive keeps real frames; Fixed and Steady Base Cap can favor even output. It may reduce real FPS and responsiveness. On by default; turn it off per game if preferred.",
              )}
              checked={
                config.adaptive_stable_cadence ??
                DEFAULT_CONFIGURATION.adaptive_stable_cadence
              }
              onChange={(value) =>
                onConfigChange(ADAPTIVE_STABLE_CADENCE, value)
              }
            />
          </PanelSectionRow>

          <PanelSectionRow>
            <Field
              label={t("GAMESCOPE_VRR_MODE", "Gamescope VRR")}
              description={t(
                "GAMESCOPE_VRR_MODE_DESC",
                "Disabling VRR lets MAKO control frame pacing. This can improve frame generation in some games but not others, so test it per game. If your device or display does not support VRR, this setting has no effect.",
              )}
              childrenLayout="below"
              childrenContainerWidth="max"
              bottomSeparator="none"
            >
              <Dropdown
                rgOptions={[
                  {
                    data: "follow-steam",
                    label: t("GAMESCOPE_VRR_FOLLOW_STEAM", "Follow Steam"),
                  },
                  { data: "on", label: t("GAMESCOPE_VRR_ON", "On") },
                  { data: "off", label: t("GAMESCOPE_VRR_OFF", "Off") },
                ]}
                selectedOption={config.gamescope_vrr_mode ?? "follow-steam"}
                onChange={(option) =>
                  onConfigChange(
                    GAMESCOPE_VRR_MODE,
                    option.data as "follow-steam" | "on" | "off",
                  )
                }
              />
            </Field>
          </PanelSectionRow>
        </>
      )}
    </>
  );
}
