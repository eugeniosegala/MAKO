import React from "react";
import {
  cleanup,
  fireEvent,
  render,
  screen,
  within,
} from "@testing-library/react";
import { afterEach, describe, expect, test, vi } from "vitest";

const navigationChildTakeFocus = vi.hoisted(() => vi.fn());

vi.mock("@decky/ui", () => ({
  Dropdown: ({
    rgOptions,
    selectedOption,
    onChange,
  }: {
    rgOptions: Array<{ data: string; label: React.ReactNode }>;
    selectedOption: string;
    onChange: (option: { data: string; label: React.ReactNode }) => void;
  }) => (
    <button
      data-testid={
        rgOptions[0]?.data === "mako-fg" ? "fg-model-dropdown" : rgOptions[0]?.data === "fixed"
          ? "frame-generation-type-dropdown" : rgOptions[0]?.data === "auto"
          ? "real-frame-priority-dropdown"
          : rgOptions.some((option) => option.data === "extra-performance")
            ? "mako-fg-mode-dropdown"
            : rgOptions.some((option) => option.data === "mouse")
              ? "fg-camera-input-dropdown"
              : rgOptions.some((option) => option.data === "wasd")
                ? "fg-movement-input-dropdown"
                : "gamescope-vrr-dropdown"
      }
      data-options={JSON.stringify(rgOptions.map((option) => option.data))}
      data-labels={JSON.stringify(rgOptions.map((option) => option.label))}
      onClick={() =>
        onChange(
          rgOptions[
            rgOptions[0]?.data === "mako-fg"
              ? 0
              : rgOptions[0]?.data === "fixed"
                ? 1
                : 2
          ],
        )
      }
    >
      {rgOptions.find((option) => option.data === selectedOption)?.label}
    </button>
  ),
  Field: ({
    label,
    description,
    children,
  }: {
    label: React.ReactNode;
    description?: React.ReactNode;
    children?: React.ReactNode;
  }) => (
    <div>
      <span>{label}</span>
      <span>{description}</span>
      {children}
    </div>
  ),
  PanelSectionRow: ({ children }: { children: React.ReactNode }) => (
    <div>{children}</div>
  ),
  ToggleField: ({
    label,
    checked,
    disabled,
    description,
    bottomSeparator,
    onChange,
  }: {
    label: React.ReactNode;
    checked: boolean;
    disabled?: boolean;
    description?: React.ReactNode;
    bottomSeparator?: string;
    onChange: (value: boolean) => void;
  }) => (
    <div>
      <button
        data-checked={String(checked)}
        data-bottom-separator={bottomSeparator ?? "default"}
        disabled={disabled}
        onClick={() => onChange(!checked)}
      >
        {label}
      </button>
      {description}
    </div>
  ),
  SliderField: ({
    label,
    description,
    value,
    disabled,
    min,
    max,
    step,
    validValues,
    notchCount,
    notchTicksVisible,
    className,
    navRef,
    onChange,
  }: {
    label: React.ReactNode;
    description?: React.ReactNode;
    value: number;
    disabled?: boolean;
    min?: number;
    max?: number;
    step?: number;
    validValues?: "steps" | "range" | ((value: number) => boolean);
    notchCount?: number;
    notchTicksVisible?: boolean;
    className?: string;
    navRef?: React.MutableRefObject<{
      BFocusWithin(): boolean;
      ChildTakeFocus(): boolean;
      TakeFocus(): boolean;
    } | null>;
    onChange?: (value: number) => void;
  }) => {
    const mountedValue = React.useRef(value);
    const container = React.useRef<HTMLDivElement>(null);
    const stalePausedInstance = value === 0 && mountedValue.current !== 0;
    React.useLayoutEffect(() => {
      if (!navRef) return;
      navRef.current = {
        BFocusWithin: () =>
          Boolean(
            container.current?.contains(
              container.current.ownerDocument.activeElement,
            ),
          ),
        ChildTakeFocus: () => {
          navigationChildTakeFocus();
          container.current?.focus();
          return true;
        },
        TakeFocus: () => false,
      };
      return () => {
        navRef.current = null;
      };
    }, [navRef]);
    return (
      <div
        ref={container}
        role="slider"
        tabIndex={disabled ? -1 : 0}
        aria-disabled={disabled}
        className={className}
        data-slider-field="true"
        data-value={value}
        data-mounted-value={mountedValue.current}
        data-min={min}
        data-max={max}
        data-step={step}
        data-valid-values={
          typeof validValues === "string" ? validValues : "callback"
        }
        data-notch-count={notchCount}
        data-notch-ticks-visible={String(Boolean(notchTicksVisible))}
      >
        {description}
        <span>{label}</span>
        <button disabled={disabled} onClick={() => onChange?.(0)}>
          Set 0x
        </button>
        <button
          disabled={disabled}
          onClick={() => {
            if (!stalePausedInstance) onChange?.(value + 1);
          }}
        >
          D-pad right
        </button>
        <button disabled={disabled} onClick={() => onChange?.(4)}>
          Set 5x
        </button>
      </div>
    );
  },
}));
vi.mock("../../src/components/MakoUi", () => ({
  MakoRevealed: ({ children }: { children: import("react").ReactNode }) => (
    <div data-mako-revealed="true">{children}</div>
  ),
  MakoInlineTip: ({
    children,
    tone,
  }: {
    children: React.ReactNode;
    tone?: string;
  }) => <div data-tone={tone}>{children}</div>,
  MakoRestartLabel: ({ label }: { label: string }) => label,
  MakoSettingRelationship: ({ children }: { children: React.ReactNode }) => (
    <div data-mako-setting-relationship="true">{children}</div>
  ),
}));
vi.mock("../../src/i18n/i18n", () => ({
  default: (
    _key: string,
    fallback: string,
    replacements: Record<string, string | number> = {},
  ) =>
    Object.entries(replacements).reduce(
      (text, [name, value]) => text.split(`{${name}}`).join(String(value)),
      fallback,
    ),
}));

import { FpsMultiplierControl } from "../../src/components/FpsMultiplierControl";
import { InfoHiddenContext } from "../../src/components/MakoInfo";
import {
  partitionedMultiplier,
  partitionedSlots,
  partitionedSplit,
} from "../../src/config/frameGenerationType";
import { getDefaults } from "../../src/config/configSchema";

afterEach(() => {
  cleanup();
  navigationChildTakeFocus.mockClear();
});

describe("Frame Generation controls", () => {
  test("one model picker selects MAKO FG, LSFG 3.1 Quality, LSFG 3.1 Performance or LSFG Next", () => {
    window.SP_REACT = React;
    const onConfigUpdate = vi.fn(async () => undefined);
    const props = {config: {...getDefaults(), frame_generation_model: "lossless-scaling"}, onConfigChange: vi.fn(), onConfigUpdate};
    const {rerender} = render(<FpsMultiplierControl {...props} />);
    const picker = () => screen.getByTestId("fg-model-dropdown");
    expect(picker().getAttribute("data-options")).toBe(
      JSON.stringify(["mako-fg", "lsfg-next", "lsfg-quality", "lsfg-performance"]),
    );
    expect(picker().getAttribute("data-labels")).toBe(
      JSON.stringify(["MAKO FG", "LSFG Next", "LSFG 3.1 Quality", "LSFG 3.1 Performance"]),
    );
    expect(picker().textContent).toBe("LSFG 3.1 Quality");
    expect(screen.queryByText("Lighter FG Model")).toBeNull();
    fireEvent.click(picker());
    expect(onConfigUpdate).toHaveBeenCalledWith({frame_generation_model: "mako-fg"});
    expect(props.onConfigChange).not.toHaveBeenCalled();

    rerender(<FpsMultiplierControl {...props} config={{...props.config, performance_mode: true}} />);
    expect(picker().textContent).toBe("LSFG 3.1 Performance");
    rerender(<FpsMultiplierControl {...props} config={{...props.config, lsfg_model: "lsfg-next", performance_mode: true}} />);
    expect(picker().textContent).toBe("LSFG Next");
    // MAKO FG-only options stay hidden while LSFG Next is selected.
    expect(screen.queryByTestId("mako-fg-mode-dropdown")).toBeNull();
    rerender(<FpsMultiplierControl {...props} config={{...props.config, frame_generation_model: "mako-fg", performance_mode: true}} />);
    expect(picker().textContent).toBe("MAKO FG");
    rerender(<FpsMultiplierControl {...props} config={{...props.config, ultra_performance: true}} />);
    expect(picker().getAttribute("data-options")).toBe(
      JSON.stringify(["mako-fg", "lsfg-next", "lsfg-performance"]),
    );
    expect(picker().textContent).toBe("LSFG 3.1 Performance");
    rerender(<FpsMultiplierControl {...props} config={{...props.config, ultra_performance: true, lsfg_model: "lsfg-next"}} />);
    expect(picker().textContent).toBe("LSFG Next");
  });
  test("keeps LSFG selectable and warns above the picker while MAKO FG runs instead", () => {
    window.SP_REACT = React;
    const onConfigUpdate = vi.fn(async () => undefined);
    const config = {
      ...getDefaults(),
      frame_generation_model: "lossless-scaling",
      performance_mode: true,
    };
    const { rerender } = render(
      <FpsMultiplierControl
        config={config}
        modelWarning={{
          missing: true,
          incompatible: false,
          lsfgNextUnavailable: false,
          untested: false,
          unverified: false,
          branchAdvice: null,
        }}
        onConfigChange={vi.fn()}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    const picker = screen.getByTestId("fg-model-dropdown");
    const warning = screen.getByRole("alert");
    expect(warning.getAttribute("data-mako-model-warning")).toBe(
      "frame-generation",
    );
    expect(warning.textContent).toBe(
      "Lossless Scaling was not found, so MAKO FG runs instead. Your LSFG choice stays saved for when it is installed.",
    );
    // The warning sits between the model's description and its picker.
    expect(
      warning.compareDocumentPosition(picker) &
        Node.DOCUMENT_POSITION_FOLLOWING,
    ).toBeTruthy();
    expect(picker.getAttribute("data-options")).toBe(
      JSON.stringify(["mako-fg", "lsfg-next", "lsfg-quality", "lsfg-performance"]),
    );
    expect(picker.textContent).toBe("LSFG 3.1 Performance");
    expect(onConfigUpdate).not.toHaveBeenCalled();
    rerender(
      <FpsMultiplierControl
        config={config}
        onConfigChange={vi.fn()}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    expect(screen.queryByRole("alert")).toBeNull();
  });
  test("refresh matching follows the target and locks its saved fallback until matching is off", () => {
    window.SP_REACT = React;
    const config = { ...getDefaults(), adaptive: true };
    const onConfigChange = vi.fn(async () => undefined);
    const onConfigUpdate = vi.fn(async () => undefined);
    const { rerender } = render(
      <FpsMultiplierControl
        config={config}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    const toggle = screen.getByText("Match Display Refresh Rate");
    expect(config.adaptive_target_refresh_rate).toBe(false);
    expect(toggle.getAttribute("data-checked")).toBe("false");
    expect(screen.getByText("Target FPS (90)")).toBeTruthy();
    const manualTarget = screen
      .getByText("Target FPS (90)")
      .closest<HTMLElement>('[data-slider-field="true"]')!;
    expect(
      manualTarget.compareDocumentPosition(toggle) &
        Node.DOCUMENT_POSITION_FOLLOWING,
    ).toBeTruthy();
    expect(
      within(manualTarget).getByText("D-pad right").hasAttribute("disabled"),
    ).toBe(false);
    fireEvent.click(toggle);
    expect(onConfigChange).toHaveBeenCalledExactlyOnceWith(
      "adaptive_target_refresh_rate",
      true,
    );
    expect(onConfigUpdate).not.toHaveBeenCalled();

    rerender(
      <FpsMultiplierControl
        config={{ ...config, adaptive_target_refresh_rate: true }}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    const fallback = screen
      .getByText("Fallback Target FPS (90)")
      .closest<HTMLElement>('[data-slider-field="true"]')!;
    expect(fallback.getAttribute("data-value")).toBe("90");
    expect(
      screen.getByText(
        "Used if refresh detection fails. Turn matching off to edit.",
      ),
    ).toBeTruthy();
    expect(
      within(fallback).getByText("D-pad right").hasAttribute("disabled"),
    ).toBe(true);
    fireEvent.click(within(fallback).getByText("D-pad right"));
    expect(onConfigChange).toHaveBeenCalledTimes(1);
    fireEvent.click(screen.getByText("Match Display Refresh Rate"));
    expect(onConfigChange).toHaveBeenLastCalledWith(
      "adaptive_target_refresh_rate",
      false,
    );
    rerender(
      <FpsMultiplierControl
        config={config}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    const restoredTarget = screen
      .getByText("Target FPS (90)")
      .closest<HTMLElement>('[data-slider-field="true"]')!;
    expect(restoredTarget.getAttribute("data-value")).toBe("90");
    fireEvent.click(within(restoredTarget).getByText("D-pad right"));
    expect(onConfigChange).toHaveBeenLastCalledWith("target_fps", 91);
    rerender(
      <FpsMultiplierControl
        config={{ ...config, adaptive: false }}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    expect(screen.queryByText("Match Display Refresh Rate")).toBeNull();
  });

  test("shows one 0x-capable multiplier slider for the selected mode", () => {
    window.SP_REACT = React;
    const onConfigChange = vi.fn(async () => undefined);
    const onConfigUpdate = vi.fn(async () => undefined);
    const defaults = { ...getDefaults(), frame_generation_model: "lossless-scaling" };
    const { rerender } = render(
      <FpsMultiplierControl
        config={{ ...defaults, adaptive: false }}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );

    expect(screen.queryByText("Fractional Adaptive")).toBeNull();
    expect(screen.queryByText("Adaptive Frame Generation")).toBeNull();
    const generationType = screen.getByTestId("frame-generation-type-dropdown");
    expect(generationType.getAttribute("data-options")).toBe(
      JSON.stringify(["fixed", "adaptive", "partitioned"]),
    );
    expect(generationType.getAttribute("data-labels")).toBe(
      JSON.stringify(["Fixed", "Adaptive", "Partitioned"]),
    );
    expect(generationType.textContent).toBe("Fixed");
    expect(screen.queryByText(/^Real FPS/)).toBeNull();
    const fixedMultiplierField = screen
      .getByText("Fixed Multiplier (2x)")
      .closest<HTMLElement>('[data-slider-field="true"]');
    expect(fixedMultiplierField).toBeTruthy();
    expect(fixedMultiplierField?.closest('[data-mako-revealed="true"]')).toBeTruthy();
    expect(fixedMultiplierField?.getAttribute("data-value")).toBe("1");
    expect(fixedMultiplierField?.getAttribute("data-min")).toBe("0");
    expect(fixedMultiplierField?.getAttribute("data-max")).toBe("4");
    expect(fixedMultiplierField?.getAttribute("data-valid-values")).toBe(
      "steps",
    );
    expect(fixedMultiplierField?.getAttribute("data-notch-count")).toBe("5");
    expect(fixedMultiplierField?.getAttribute("data-notch-ticks-visible")).toBe(
      "true",
    );
    expect(screen.queryByText(/Maximum Adaptive Multiplier/)).toBeNull();
    const smoothCadence = screen.getByText("Smooth Cadence");
    expect(
      screen
        .getByText("Fixed Multiplier (2x)")
        .compareDocumentPosition(smoothCadence) &
        Node.DOCUMENT_POSITION_FOLLOWING,
    ).not.toBe(0);
    expect(
      smoothCadence.compareDocumentPosition(screen.getByText("Gamescope VRR")) &
        Node.DOCUMENT_POSITION_FOLLOWING,
    ).not.toBe(0);
    expect(
      within(fixedMultiplierField as HTMLElement).getByText(
        /2x–5x sets a constant output ratio/,
      ),
    ).toBeTruthy();
    expect(
      screen.getByText(
        /Partitioned keeps the real FPS you choose and generates the rest up to the display refresh rate/,
      ),
    ).toBeTruthy();
    expect(
      screen.queryByText(/MAKO prepares and swaps private resources live/),
    ).toBeNull();
    expect(screen.queryByText(/may require a restart/)).toBeNull();
    fireEvent.click(
      within(fixedMultiplierField as HTMLElement).getByText("Set 5x"),
    );
    expect(onConfigUpdate).toHaveBeenCalledWith({
      frame_generation_enabled: true,
      multiplier: 5,
    });

    rerender(
      <FpsMultiplierControl
        config={{ ...defaults, adaptive: true }}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );

    expect(
      screen.getByTestId("frame-generation-type-dropdown").textContent,
    ).toBe("Adaptive");
    expect(
      screen.getByText("Fractional Adaptive").getAttribute("data-checked"),
    ).toBe("false");
    expect(screen.queryByText("Real Frame Priority")).toBeNull();
    expect(
      screen.queryByText(/MAKO prepares and swaps private resources live/),
    ).toBeNull();
    const adaptiveMultiplierField = screen
      .getByText("Maximum Adaptive Multiplier (3x)")
      .closest<HTMLElement>('[data-slider-field="true"]');
    expect(adaptiveMultiplierField).toBeTruthy();
    expect(screen.queryByText(/Fixed Multiplier/)).toBeNull();
    expect(
      screen.getByText(
        "Overrides Real FPS Limit. Cannot be combined with Fractional Adaptive or Dynamic Cadence Recovery.",
      ),
    ).toBeTruthy();
    expect(
      within(adaptiveMultiplierField as HTMLElement).getByText(
        /interpolation ceiling, not a fixed ratio/,
      ).style.paddingBottom,
    ).toBe("2px");
    expect(
      within(adaptiveMultiplierField as HTMLElement).getByText(
        /Set it only as high as needed to reach Target FPS/,
      ),
    ).toBeTruthy();
    fireEvent.click(
      within(adaptiveMultiplierField as HTMLElement).getByText("Set 5x"),
    );
    expect(onConfigUpdate).toHaveBeenLastCalledWith({
      frame_generation_enabled: true,
      adaptive_max_multiplier: 5,
    });
  });

  test("offers MAKO FG Mode only with MAKO FG", () => {
    window.SP_REACT = React;
    const onConfigChange = vi.fn(async () => undefined);
    const onConfigUpdate = vi.fn(async () => undefined);
    const props = { onConfigChange, onConfigUpdate };
    const { rerender } = render(
      <FpsMultiplierControl config={getDefaults()} {...props} />,
    );
    expect(screen.getByText("MAKO FG Mode")).toBeTruthy();
    expect(
      screen.getByTestId("mako-fg-mode-dropdown").getAttribute("data-options"),
    ).toBe(
      JSON.stringify(["quality", "balanced", "performance", "extra-performance"]),
    );
    fireEvent.click(screen.getByTestId("mako-fg-mode-dropdown"));
    expect(onConfigChange).toHaveBeenCalledWith("mako_fg_mode", "performance");
    rerender(
      <FpsMultiplierControl
        config={{ ...getDefaults(), frame_generation_model: "lossless-scaling" }}
        {...props}
      />,
    );
    expect(screen.queryByText("MAKO FG Mode")).toBeNull();
  });

  test("Motion Boost steps through all levels and leaves Off with a controller", () => {
    window.SP_REACT = React;
    const onConfigChange = vi.fn(async () => undefined);
    const onConfigUpdate = vi.fn(async () => undefined);
    const editor = (level: string) => (
      <FpsMultiplierControl
        config={{ ...getDefaults(), frame_generation_model: "mako-fg", fg_motion_boost: level }}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />
    );
    const { rerender } = render(editor("extreme"));
    const slider = (label: string) =>
      screen.getByText(`Motion Boost (${label})`).closest<HTMLElement>('[role="slider"]')!;
    const zero = within(slider("Extreme")).getByText("Set 0x");
    zero.focus();
    fireEvent.click(zero);
    expect(onConfigChange).toHaveBeenLastCalledWith("fg_motion_boost", "off");
    rerender(editor("off"));
    expect(slider("Off").contains(document.activeElement)).toBe(true);
    for (const [label, value] of [["Off", "medium"], ["Medium", "strong"], ["Strong", "extreme"]]) {
      fireEvent.click(within(slider(label)).getByText("D-pad right"));
      expect(onConfigChange).toHaveBeenLastCalledWith("fg_motion_boost", value);
      rerender(editor(value));
    }
    expect(slider("Extreme").dataset.value).toBe("3");
    expect(onConfigUpdate).not.toHaveBeenCalled();
    rerender(editor("mild"));
    expect(slider("Medium").dataset.value).toBe("1");
  });

  test("offers optional MAKO FG camera and movement controls", () => {
    window.SP_REACT = React;
    const onConfigChange = vi.fn(async () => undefined);
    const onConfigUpdate = vi.fn(async () => undefined);
    const { rerender } = render(
      <FpsMultiplierControl
        config={{ ...getDefaults(), frame_generation_model: "mako-fg" }}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    const camera = screen.getByTestId("fg-camera-input-dropdown");
    const movement = screen.getByTestId("fg-movement-input-dropdown");
    const boost = screen.getByText("Motion Boost (Off)").closest<HTMLElement>('[role="slider"]')!;
    expect(camera.compareDocumentPosition(boost) & Node.DOCUMENT_POSITION_FOLLOWING).toBeTruthy();
    expect(boost.dataset.value).toBe("0");
    expect(boost.dataset.min).toBe("0");
    expect(boost.dataset.max).toBe("3");
    expect(boost.dataset.step).toBe("1");
    expect(boost.dataset.validValues).toBe("steps");
    expect(boost.dataset.notchCount).toBe("4");
    expect(boost.dataset.notchTicksVisible).toBe("true");
    fireEvent.click(within(boost).getByText("D-pad right"));
    expect(onConfigChange).toHaveBeenCalledWith("fg_motion_boost", "medium");
    expect(camera.textContent).toBe("Off");
    expect(movement.textContent).toBe("Off");
    expect(
      movement.compareDocumentPosition(camera) &
        Node.DOCUMENT_POSITION_FOLLOWING,
    ).toBeTruthy();
    expect(JSON.parse(camera.getAttribute("data-options") ?? "[]")).toEqual([
      "off",
      "left-stick",
      "right-stick",
      "mouse",
    ]);
    expect(JSON.parse(movement.getAttribute("data-options") ?? "[]")).toEqual([
      "off",
      "left-stick",
      "right-stick",
      "wasd",
      "arrows",
    ]);
    for (const dropdown of [movement, camera]) {
      const labels = JSON.parse(dropdown.getAttribute("data-labels") ?? "[]");
      expect(labels.slice(0, 3)).toEqual(["Off", "Left stick", "Right stick"]);
    }
    fireEvent.click(camera);
    expect(onConfigChange).toHaveBeenCalledWith("fg_camera_input", "right-stick");
    fireEvent.click(movement);
    expect(onConfigChange).toHaveBeenCalledWith(
      "fg_movement_input",
      "right-stick",
    );
    rerender(
      <FpsMultiplierControl
        config={{
          ...getDefaults(),
          frame_generation_model: "mako-fg",
          fg_camera_input: "mouse",
          fg_movement_input: "unknown",
          fg_motion_boost: "extreme",
        }}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    expect(screen.getByText("Motion Boost (Extreme)")).toBeTruthy();
    expect(screen.getByTestId("fg-camera-input-dropdown").textContent).toBe(
      "Mouse",
    );
    expect(screen.getByTestId("fg-movement-input-dropdown").textContent).toBe(
      "Off",
    );
    rerender(
      <FpsMultiplierControl
        config={{ ...getDefaults(), frame_generation_model: "lossless-scaling" }}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    expect(screen.queryByTestId("fg-camera-input-dropdown")).toBeNull();
    expect(screen.queryByText(/^Motion Boost \(/)).toBeNull();
    expect(screen.queryByTestId("fg-movement-input-dropdown")).toBeNull();
  });

  test("uses 0x as the live generation switch without collapsing saved controls", () => {
    window.SP_REACT = React;
    const config = {
      ...getDefaults(),
      frame_generation_enabled: false,
      adaptive: true,
      adaptive_auto_base_fps_cap: false,
    };
    const onConfigChange = vi.fn(async () => undefined);
    const onConfigUpdate = vi.fn(async () => undefined);

    const { rerender } = render(
      <FpsMultiplierControl
        config={config}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );

    expect(
      screen
        .getByText("Enable Frame-gen (Restart)")
        .getAttribute("data-checked"),
    ).toBe("true");
    expect(
      screen.getByText(/Enable before launch to load Frame Generation/),
    ).toBeTruthy();
    expect(
      screen.getByTestId("frame-generation-type-dropdown").textContent,
    ).toBe("Adaptive");
    expect(screen.getByText("Real Frame Priority")).toBeTruthy();
    // Adaptive's options sit in a band under the type, and Fractional's own option in a band inside it.
    const revealedLevels = (element: Element) => {
      let levels = 0;
      for (let node = element.parentElement; node; node = node.parentElement)
        if (node.getAttribute("data-mako-revealed") === "true") levels += 1;
      return levels;
    };
    expect(revealedLevels(screen.getByTestId("frame-generation-type-dropdown"))).toBe(0);
    expect(revealedLevels(screen.getByText("Real Frame Priority"))).toBe(2);
    expect(revealedLevels(screen.getByText("Gamescope VRR"))).toBe(0);
    expect(screen.getByText("Gamescope VRR")).toBeTruthy();
    const vrr = screen.getByTestId("gamescope-vrr-dropdown");
    expect(vrr.textContent).toBe("Follow Steam");
    fireEvent.click(vrr);
    expect(onConfigChange).toHaveBeenCalledWith("gamescope_vrr_mode", "off");
    expect(
      screen.getByText(
        "Automatic keeps Fractional Adaptive's current behavior. Real FPS Limit remains available.",
      ),
    ).toBeTruthy();
    const realFramePriority = screen.getByTestId(
      "real-frame-priority-dropdown",
    );
    expect(realFramePriority.textContent).toBe("Automatic");
    expect(
      JSON.parse(realFramePriority.getAttribute("data-options") || "[]"),
    ).toEqual(["auto", "low", "medium", "high", "very-high"]);
    expect(
      JSON.parse(realFramePriority.getAttribute("data-labels") || "[]"),
    ).toEqual([
      "Automatic",
      "Low — up to 54 real FPS (60% of target)",
      "Medium — up to 60 real FPS (67% of target)",
      "High — up to 67.5 real FPS (75% of target)",
      "Very High — up to 72 real FPS (80% of target)",
    ]);
    fireEvent.click(realFramePriority);
    expect(onConfigUpdate).toHaveBeenCalledWith({
      adaptive_fractional_real_frame_priority: "medium",
      dynamic_cadence_recovery: false,
    });
    expect(screen.getByText(/Target FPS \(90\)$/)).toBeTruthy();
    const pausedAdaptiveMultiplier = screen
      .getByText("Maximum Adaptive Multiplier (0x)")
      .closest<HTMLElement>('[data-slider-field="true"]');
    expect(pausedAdaptiveMultiplier?.getAttribute("data-value")).toBe("0");
    expect(screen.queryByText(/Fixed Multiplier/)).toBeNull();

    fireEvent.click(
      within(pausedAdaptiveMultiplier as HTMLElement).getByText("D-pad right"),
    );
    expect(onConfigUpdate).toHaveBeenCalledWith({
      frame_generation_enabled: true,
      adaptive_max_multiplier: 2,
    });
    fireEvent.click(
      within(pausedAdaptiveMultiplier as HTMLElement).getByText("Set 5x"),
    );
    expect(onConfigUpdate).toHaveBeenCalledWith({
      frame_generation_enabled: true,
      adaptive_max_multiplier: 5,
    });

    rerender(
      <FpsMultiplierControl
        config={{ ...config, frame_generation_enabled: true }}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );

    expect(
      screen.getByTestId("frame-generation-type-dropdown").textContent,
    ).toBe("Adaptive");
    const activeAdaptiveMultiplier = screen
      .getByText("Maximum Adaptive Multiplier (3x)")
      .closest<HTMLElement>('[data-slider-field="true"]');
    expect(screen.getByText(/Target FPS \(90\)$/)).toBeTruthy();
    fireEvent.click(
      within(activeAdaptiveMultiplier as HTMLElement).getByText("Set 0x"),
    );
    expect(onConfigChange).toHaveBeenLastCalledWith(
      "frame_generation_enabled",
      false,
    );

    rerender(
      <FpsMultiplierControl
        config={{ ...config, target_fps: 120 }}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    expect(
      JSON.parse(
        screen
          .getByTestId("real-frame-priority-dropdown")
          .getAttribute("data-labels") || "[]",
      ),
    ).toEqual([
      "Automatic",
      "Low — up to 72 real FPS (60% of target)",
      "Medium — up to 80 real FPS (67% of target)",
      "High — up to 90 real FPS (75% of target)",
      "Very High — up to 96 real FPS (80% of target)",
    ]);

    rerender(
      <FpsMultiplierControl
        config={{
          ...config,
          target_fps: 120,
          adaptive_fractional_real_frame_priority: "medium",
        }}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    expect(
      screen.getByText(
        "At 120 FPS, expect about 80 real and 40 generated FPS (2:1). Actual rates vary. This overrides Real FPS Limit.",
      ),
    ).toBeTruthy();
  });

  test("remounts Fixed at 0x and restores active slider input", () => {
    window.SP_REACT = React;
    const onConfigChange = vi.fn(async () => undefined);
    const onConfigUpdate = vi.fn(async () => undefined);
    const activeConfig = {
      ...getDefaults(),
      adaptive: false,
      frame_generation_enabled: true,
      multiplier: 2,
    };
    const { rerender } = render(
      <FpsMultiplierControl
        config={activeConfig}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );

    const multiplier = screen.getByText("Fixed Multiplier (2x)").closest<HTMLElement>('[role="slider"]')!;
    const setZero = within(multiplier).getByText("Set 0x");
    setZero.focus();
    fireEvent.click(setZero);
    expect(onConfigChange).toHaveBeenCalledWith(
      "frame_generation_enabled",
      false,
    );
    rerender(
      <FpsMultiplierControl
        config={{ ...activeConfig, frame_generation_enabled: false }}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );

    const pausedMultiplier = screen
      .getByText("Fixed Multiplier (0x)")
      .closest<HTMLElement>('[data-slider-field="true"]');
    expect(pausedMultiplier).toBeTruthy();
    expect(pausedMultiplier?.getAttribute("data-mounted-value")).toBe("0");
    expect(navigationChildTakeFocus).toHaveBeenCalledTimes(1);
    expect(pausedMultiplier?.contains(document.activeElement)).toBe(true);
    const dpadRight = within(pausedMultiplier!).getByText("D-pad right");
    dpadRight.focus();
    fireEvent.click(dpadRight);
    expect(onConfigUpdate).toHaveBeenCalledWith({
      frame_generation_enabled: true,
      multiplier: 2,
    });
    rerender(
      <FpsMultiplierControl
        config={activeConfig}
        onConfigChange={onConfigChange}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    const resumedMultiplier = screen
      .getByText("Fixed Multiplier (2x)")
      .closest<HTMLElement>('[data-slider-field="true"]');
    expect(navigationChildTakeFocus).toHaveBeenCalledTimes(2);
    expect(resumedMultiplier?.contains(document.activeElement)).toBe(true);
  });

  test("collapses Frame Generation controls only when provisioning is off", () => {
    window.SP_REACT = React;
    const config = {
      ...getDefaults(),
      frame_generation_provisioned: false,
    };
    const onConfigChange = vi.fn(async () => undefined);

    render(
      <FpsMultiplierControl
        config={config}
        onConfigChange={onConfigChange}
        onConfigUpdate={vi.fn(async () => undefined)}
      />,
    );

    const provision = screen.getByText("Enable Frame-gen (Restart)");
    expect(provision.getAttribute("data-checked")).toBe("false");
    expect(provision.getAttribute("data-bottom-separator")).toBe("none");
    expect(screen.queryByText("Frame Generation Type")).toBeNull();
    expect(screen.queryByText(/Fixed Multiplier/)).toBeNull();
    expect(screen.queryByText(/Maximum Adaptive Multiplier/)).toBeNull();
    expect(
      screen.queryByText(
        /0x pauses generation live without unloading resources/,
      ),
    ).toBeNull();

    fireEvent.click(provision);
    expect(onConfigChange).toHaveBeenCalledWith(
      "frame_generation_provisioned",
      true,
    );
  });

  test("choosing Adaptive keeps its saved Steady or Fractional choice", () => {
    window.SP_REACT = React;
    const onConfigUpdate = vi.fn(async () => undefined);
    const fractionalConfig = {
      ...getDefaults(),
      adaptive: false,
      adaptive_auto_base_fps_cap: false,
      target_fps: 120,
      adaptive_max_multiplier: 4,
      adaptive_stable_cadence: false,
      dynamic_cadence_recovery: true,
    };

    render(
      <FpsMultiplierControl
        config={fractionalConfig}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={onConfigUpdate}
      />,
    );

    // The mocked type dropdown picks its second option, Adaptive.
    fireEvent.click(screen.getByTestId("frame-generation-type-dropdown"));
    expect(onConfigUpdate).toHaveBeenCalledWith({ adaptive: true });
  });

  test("Partitioned sets its split with one Real FPS slider and picks the multiplier", () => {
    window.SP_REACT = React;
    const onConfigUpdate = vi.fn(async () => undefined);
    const config = {
      ...getDefaults(),
      adaptive: false,
      multiplier: 3,
      partitioned_real_fps: 50,
      base_fps_cap: 0,
    };
    const { rerender } = render(
      <FpsMultiplierControl
        config={config}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={onConfigUpdate}
      />,
    );

    expect(
      screen.getByTestId("frame-generation-type-dropdown").textContent,
    ).toBe("Partitioned");
    expect(screen.queryByText(/Fixed Multiplier/)).toBeNull();
    expect(screen.queryByText(/Target FPS/)).toBeNull();
    const realFps = screen
      .getByText("Real FPS (50 · 2.4x)")
      .closest<HTMLElement>('[data-slider-field="true"]');
    // Its positions number a stop at every real FPS from 24 to 119, then 120, which pauses.
    expect(realFps?.getAttribute("data-min")).toBe("1");
    expect(realFps?.getAttribute("data-max")).toBe("97");
    expect(realFps?.getAttribute("data-value")).toBe("27");
    const split = realFps?.querySelector<HTMLElement>(
      '[data-mako-partitioned-split="true"]',
    );
    expect(split).toBeTruthy();
    expect(realFps?.closest('[data-mako-revealed="true"]')).toBeTruthy();
    expect(within(split as HTMLElement).getByText("50 real")).toBeTruthy();
    expect(within(split as HTMLElement).getByText("up to 3x assuming 120 Hz")).toBeTruthy();
    expect(within(split as HTMLElement).getByText("70 generated")).toBeTruthy();
    // Every real frame gets one generated frame and 20 get a second, each slot in its own colour.
    const pieces = [
      ...(split as HTMLElement).querySelectorAll<HTMLElement>("[data-mako-partitioned-piece]"),
    ];
    expect(pieces.map((piece) => piece.getAttribute("data-mako-partitioned-piece"))).toEqual([
      "real",
      "slot-1",
      "slot-2",
    ]);
    expect(pieces.map((piece) => piece.style.flexGrow)).toEqual(["50", "50", "20"]);
    expect(new Set(pieces.map((piece) => piece.style.background)).size).toBe(3);
    expect(screen.queryByText(/is lower and applies instead/)).toBeNull();

    fireEvent.click(within(realFps as HTMLElement).getByText("D-pad right"));
    expect(onConfigUpdate).toHaveBeenLastCalledWith({
      frame_generation_enabled: true,
      partitioned_real_fps: 51,
      multiplier: 3,
      dynamic_cadence_recovery: false,
    });
    rerender(
      <FpsMultiplierControl
        config={{ ...config, partitioned_real_fps: 60, multiplier: 2 }}
        displayRefreshHz={120}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    expect(screen.getByText("up to 2x at 120 Hz")).toBeTruthy();
    expect(screen.getByText("60 generated")).toBeTruthy();

    // The right end pauses generation and keeps the split.
    rerender(
      <FpsMultiplierControl
        config={{ ...config, frame_generation_enabled: false }}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    const paused = screen
      .getByText("Real FPS (Paused)")
      .closest<HTMLElement>('[data-slider-field="true"]');
    expect(paused?.getAttribute("data-value")).toBe("97");
    expect(within(paused as HTMLElement).getByText("Generation paused")).toBeTruthy();
    expect(
      (paused as HTMLElement).querySelectorAll('[data-mako-partitioned-piece^="slot-"]'),
    ).toHaveLength(0);
  });

  test("Partitioned's slider and bar agree on every split, with the bar always filling the display", () => {
    window.SP_REACT = React;
    const pieces = (container: HTMLElement) =>
      [...container.querySelectorAll<HTMLElement>("[data-mako-partitioned-piece]")].map((piece) => [
        piece.getAttribute("data-mako-partitioned-piece"),
        Number(piece.style.flexGrow),
      ]);
    const cases: { real: number; limit?: number; refresh?: number }[] = [
      ...[24, 29, 30, 37, 40, 45, 50, 57, 60, 70, 89, 100, 119].map((real) => ({ real })),
      { real: 60, limit: 45 },
      { real: 50, limit: 90 },
      { real: 45, refresh: 90 },
      { real: 18, refresh: 90 },
    ];
    for (const { real, limit = 0, refresh = 120 } of cases) {
      const applied = limit > 0 ? Math.min(real, limit) : real;
      const multiplier = partitionedMultiplier(applied, refresh);
      const { container, unmount } = render(
        <FpsMultiplierControl
          config={{
            ...getDefaults(),
            adaptive: false,
            multiplier,
            partitioned_real_fps: real,
            base_fps_cap: limit,
          }}
          displayRefreshHz={refresh}
          onConfigChange={vi.fn(async () => undefined)}
          onConfigUpdate={vi.fn(async () => undefined)}
        />,
      );
      const slider = within(container)
        .getByText(/^Real FPS \(/)
        .closest<HTMLElement>('[data-slider-field="true"]');
      const split = partitionedSplit(applied, multiplier, refresh);
      const expected = [
        ["real", applied],
        ...partitionedSlots(split).map((count, index) => [`slot-${index + 1}`, count]),
      ];
      // The handle sits on the stop for the real FPS the bar shows, and real plus generated pieces fill the refresh
      // rate.
      const first = Math.ceil(refresh / 5);
      expect({ real, limit, refresh, value: slider?.getAttribute("data-value") }).toEqual({
        real,
        limit,
        refresh,
        value: String(applied - first + 1),
      });
      expect({ real, limit, refresh, pieces: pieces(container) }).toEqual({
        real,
        limit,
        refresh,
        pieces: expected,
      });
      expect(expected.reduce((sum, [, count]) => sum + Number(count), 0)).toBe(refresh);
      unmount();
    }

    // A multiplier saved before the split was re-picked shows the refresh slots it leaves empty.
    const { container } = render(
      <FpsMultiplierControl
        config={{ ...getDefaults(), adaptive: false, multiplier: 2, partitioned_real_fps: 30, base_fps_cap: 0 }}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={vi.fn(async () => undefined)}
      />,
    );
    expect(pieces(container)).toEqual([
      ["real", 30],
      ["slot-1", 30],
      ["unfilled", 60],
    ]);
  });

  test("Partitioned keeps its split bar when info is hidden", () => {
    window.SP_REACT = React;
    const config = {
      ...getDefaults(),
      adaptive: false,
      multiplier: 3,
      partitioned_real_fps: 60,
      base_fps_cap: 45,
    };
    const shown = render(
      <FpsMultiplierControl
        config={config}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={vi.fn(async () => undefined)}
      />,
    );
    const visibleSplit = shown.container.querySelector<HTMLElement>(
      '[data-mako-partitioned-split="true"]',
    );
    // Below the description text the bar gets more room than under the slider alone.
    expect(visibleSplit?.style.paddingTop).toBe("10px");
    expect(screen.getByText(/Slide left for more generated frames/)).toBeTruthy();
    expect(screen.getByText(/is lower and applies instead/)).toBeTruthy();
    shown.unmount();

    const { container } = render(
      <InfoHiddenContext.Provider value={true}>
        <FpsMultiplierControl
          config={config}
          onConfigChange={vi.fn(async () => undefined)}
          onConfigUpdate={vi.fn(async () => undefined)}
        />
      </InfoHiddenContext.Provider>,
    );
    const split = container.querySelector<HTMLElement>(
      '[data-mako-partitioned-split="true"]',
    );
    expect(split?.getAttribute("data-mako-info-keep")).toBe("true");
    expect(split?.style.paddingTop).toBe("6px");
    expect(within(split as HTMLElement).getByText("45 real")).toBeTruthy();
    expect(within(split as HTMLElement).getByText("75 generated")).toBeTruthy();
    expect(within(split as HTMLElement).getByText("up to 3x assuming 120 Hz")).toBeTruthy();
    expect(screen.queryByText(/Slide left for more generated frames/)).toBeNull();
    expect(screen.queryByText(/is lower and applies instead/)).toBeNull();
  });

  test("Partitioned sizes its split by the refresh rate the Renderer reports", () => {
    window.SP_REACT = React;
    const onConfigUpdate = vi.fn(async () => undefined);
    render(
      <FpsMultiplierControl
        config={{
          ...getDefaults(),
          adaptive: false,
          multiplier: 2,
          partitioned_real_fps: 45,
          base_fps_cap: 0,
        }}
        displayRefreshHz={90}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    const realFps = screen
      .getByText("Real FPS (45 · 2x)")
      .closest<HTMLElement>('[data-slider-field="true"]');
    // 18 to 89, then 90.
    expect(realFps?.getAttribute("data-min")).toBe("1");
    expect(realFps?.getAttribute("data-max")).toBe("73");
    expect(within(realFps as HTMLElement).getByText("up to 2x at 90 Hz")).toBeTruthy();
    expect(within(realFps as HTMLElement).getByText("45 generated")).toBeTruthy();
    fireEvent.click(within(realFps as HTMLElement).getByText("D-pad right"));
    expect(onConfigUpdate).toHaveBeenLastCalledWith({
      frame_generation_enabled: true,
      partitioned_real_fps: 46,
      multiplier: 2,
      dynamic_cadence_recovery: false,
    });
  });

  test("Partitioned updates a 30 FPS preview when the game reports 90 Hz without rewriting the saved ceiling", () => {
    window.SP_REACT = React;
    const props = {
      config: { ...getDefaults(), adaptive: false, multiplier: 4, partitioned_real_fps: 30 },
      onConfigChange: vi.fn(),
      onConfigUpdate: vi.fn(),
    };
    const { rerender } = render(<FpsMultiplierControl {...props} />);
    expect(screen.getByText("90 generated")).toBeTruthy();
    rerender(<FpsMultiplierControl {...props} displayRefreshHz={90} />);
    expect(screen.getByText("Real FPS (30 · 3x)")).toBeTruthy();
    expect(screen.getByText("60 generated")).toBeTruthy();
    expect(screen.getByText("up to 4x at 90 Hz")).toBeTruthy();
    expect(props.onConfigChange).not.toHaveBeenCalled();
    expect(props.onConfigUpdate).not.toHaveBeenCalled();
    const slider = screen.getByText("Real FPS (30 · 3x)").closest<HTMLElement>('[role="slider"]')!;
    fireEvent.click(within(slider).getByText("D-pad right"));
    expect(props.onConfigUpdate).toHaveBeenCalledWith(expect.objectContaining({
      partitioned_real_fps: 31,
      multiplier: 3,
    }));
  });

  test("a Steam limit changes the slider range, counts and ratio without changing the profile", () => {
    window.SP_REACT = React;
    const props = {
      config: { ...getDefaults(), adaptive: false, multiplier: 3, partitioned_real_fps: 30 },
      onConfigChange: vi.fn(),
      onConfigUpdate: vi.fn(),
      displayRefreshHz: 90,
    };
    const view = render(<FpsMultiplierControl {...props} partitionedOutputLimitFps={45} />);
    expect(screen.getByText("Steam limit 45 FPS")).toBeTruthy();
    expect(view.container.querySelector('[data-mako-partitioned-piece="unfilled"]')).toBeNull();
    expect(screen.getByText("30 real")).toBeTruthy();
    expect(screen.getByText("15 generated")).toBeTruthy();
    expect(screen.getByText("Real FPS (30 · 1.5x)")).toBeTruthy();
    view.rerender(<FpsMultiplierControl {...props} partitionedOutputLimitFps={20} />);
    expect(screen.getByText("20 real")).toBeTruthy();
    expect(screen.getByText("0 generated")).toBeTruthy();
    const limited = screen.getByText("Real FPS (20 · 1x)").closest<HTMLElement>('[role="slider"]')!;
    expect(limited.dataset.value).toBe(limited.dataset.max);
    for (const limit of [90, null]) {
      view.rerender(<FpsMultiplierControl {...props} partitionedOutputLimitFps={limit} />);
      expect(screen.getByText("Real FPS (30 · 3x)")).toBeTruthy();
      expect(screen.getByText("30 real")).toBeTruthy();
      expect(screen.getByText("60 generated")).toBeTruthy();
      expect(screen.getByText("up to 3x at 90 Hz")).toBeTruthy();
    }
    expect(props.onConfigUpdate).not.toHaveBeenCalled();
    expect(props.onConfigChange).not.toHaveBeenCalled();
  });

  test("a 90 FPS Steam cap on 120 Hz puts 2x at 45 while MAKO's 90 real FPS cap alone leaves 2x at 60", () => {
    window.SP_REACT = React;
    const onConfigUpdate = vi.fn();
    const editor = (real: number, steam: number | null, game = 90) => (
      <FpsMultiplierControl
        config={{
          ...getDefaults(), adaptive: false, multiplier: 3,
          partitioned_real_fps: real, base_fps_cap: game,
        }}
        displayRefreshHz={120}
        partitionedOutputLimitFps={steam}
        onConfigChange={vi.fn()}
        onConfigUpdate={onConfigUpdate}
      />
    );
    const view = render(editor(60, null));
    expect(screen.getByText("Real FPS (60 · 2x)")).toBeTruthy();
    expect(screen.getByText("60 generated")).toBeTruthy();
    view.rerender(editor(60, 90));
    expect(screen.getByText("Real FPS (60 · 1.5x)")).toBeTruthy();
    expect(screen.getByText("30 generated")).toBeTruthy();
    view.rerender(editor(45, 90));
    const slider = screen.getByText("Real FPS (45 · 2x)").closest<HTMLElement>('[role="slider"]')!;
    expect(slider.dataset.max).toBe("73");
    expect(slider.dataset.value).toBe("28");
    expect(screen.getByText("45 real")).toBeTruthy();
    expect(screen.getByText("45 generated")).toBeTruthy();
    expect(screen.getByText("Steam limit 90 FPS")).toBeTruthy();
    expect(screen.queryByText(/120 Hz/)).toBeNull();
    expect(view.container.querySelector('[data-mako-partitioned-piece="unfilled"]')).toBeNull();
    expect(onConfigUpdate).not.toHaveBeenCalled();
    fireEvent.click(within(slider).getByText("D-pad right"));
    expect(onConfigUpdate).toHaveBeenCalledWith(expect.objectContaining({
      partitioned_real_fps: 46, multiplier: 3,
    }));
    view.rerender(editor(50, 90, 40));
    expect(screen.getByText("40 real")).toBeTruthy();
    expect(screen.getByText("50 generated")).toBeTruthy();
    expect(screen.getByText("Real FPS Limit (40 FPS) is lower and applies instead.")).toBeTruthy();
    view.rerender(editor(89, 90));
    fireEvent.click(within(slider).getByText("D-pad right"));
    expect(onConfigUpdate).toHaveBeenLastCalledWith({ frame_generation_enabled: false });
    view.rerender(editor(50, null));
    expect(screen.getByText("Real FPS (50 · 2.4x)")).toBeTruthy();
    expect(screen.getByText("70 generated")).toBeTruthy();
  });

  test("Partitioned reads a Real FPS at or above the refresh rate as paused", () => {
    window.SP_REACT = React;
    render(
      <FpsMultiplierControl
        config={{
          ...getDefaults(),
          adaptive: false,
          multiplier: 2,
          partitioned_real_fps: 115,
          base_fps_cap: 0,
        }}
        displayRefreshHz={60}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={vi.fn(async () => undefined)}
      />,
    );
    // A profile saved at 115 on a 120 Hz display generates nothing at 60 Hz.
    expect(screen.getByText("Real FPS (Paused)")).toBeTruthy();
    expect(screen.queryByText("Real FPS (59 · 2x)")).toBeNull();
  });

  test("Partitioned shows a lower Real FPS Limit taking over its split", () => {
    window.SP_REACT = React;
    render(
      <FpsMultiplierControl
        config={{
          ...getDefaults(),
          adaptive: false,
          multiplier: 2,
          partitioned_real_fps: 60,
          base_fps_cap: 45,
        }}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={vi.fn(async () => undefined)}
      />,
    );
    // The slider shows the real FPS that applies, with the reason beside it.
    const realFps = screen
      .getByText("Real FPS (45 · 2x)")
      .closest<HTMLElement>('[data-slider-field="true"]');
    expect(realFps?.getAttribute("data-value")).toBe("22");
    expect(
      within(realFps as HTMLElement).getByText(
        "Real FPS Limit (45 FPS) is lower and applies instead.",
      ),
    ).toBeTruthy();
    expect(within(realFps as HTMLElement).getByText("45 real")).toBeTruthy();
    expect(within(realFps as HTMLElement).getByText("45 generated")).toBeTruthy();
  });

  test("uses the canonical steady-cap default for a partial legacy config", () => {
    window.SP_REACT = React;
    const defaults = getDefaults();
    const {
      adaptive_auto_base_fps_cap: _missingSteadyCap,
      ...legacyPartialConfig
    } = { ...defaults, adaptive: true };

    render(
      <FpsMultiplierControl
        config={legacyPartialConfig as ReturnType<typeof getDefaults>}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={vi.fn(async () => undefined)}
      />,
    );

    expect(
      screen.getByText("Steady Base Cap (45 FPS)").getAttribute("data-checked"),
    ).toBe("true");
  });

  test("shows Recovery's fractional state and Steady Base Cap changes disable Recovery", () => {
    window.SP_REACT = React;
    const defaults = getDefaults();
    const onConfigUpdate = vi.fn(async () => undefined);

    render(
      <FpsMultiplierControl
        config={{
          ...defaults,
          adaptive: true,
          adaptive_auto_base_fps_cap: false,
          dynamic_cadence_recovery: true,
        }}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={onConfigUpdate}
      />,
    );

    expect(screen.queryByText("Dynamic Cadence Recovery")).toBeNull();
    expect(
      screen.getByTestId("frame-generation-type-dropdown").textContent,
    ).toBe("Adaptive");
    const steady = screen.getByText("Steady Base Cap (45 FPS)");
    expect(steady.getAttribute("data-checked")).toBe("false");
    expect((steady as HTMLButtonElement).disabled).toBe(false);

    fireEvent.click(steady);
    expect(onConfigUpdate).toHaveBeenCalledWith({
      adaptive_auto_base_fps_cap: true,
      dynamic_cadence_recovery: false,
    });
  });

  test("Fractional Adaptive inside Adaptive turns Steady Base Cap off", () => {
    window.SP_REACT = React;
    const onConfigUpdate = vi.fn(async () => undefined);
    render(
      <FpsMultiplierControl
        config={{
          ...getDefaults(),
          adaptive: true,
          adaptive_auto_base_fps_cap: true,
          dynamic_cadence_recovery: false,
        }}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    const fractional = screen.getByText("Fractional Adaptive");
    expect(fractional.getAttribute("data-checked")).toBe("false");
    fireEvent.click(fractional);
    expect(onConfigUpdate).toHaveBeenCalledWith({
      adaptive: true,
      adaptive_auto_base_fps_cap: false,
      dynamic_cadence_recovery: false,
    });
  });

  test("Partitioned's slider stops at a set Real FPS Limit", () => {
    window.SP_REACT = React;
    const onConfigUpdate = vi.fn(async () => undefined);
    render(
      <FpsMultiplierControl
        config={{
          ...getDefaults(),
          adaptive: false,
          multiplier: 2,
          partitioned_real_fps: 90,
          base_fps_cap: 90,
        }}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    const realFps = screen
      .getByText("Real FPS (90 · 1.3x)")
      .closest<HTMLElement>('[data-slider-field="true"]');
    // The steps end at the limit, 24 to 90, and the next stop pauses, so D-pad right from the limit pauses.
    expect(realFps?.getAttribute("data-max")).toBe("68");
    expect(realFps?.getAttribute("data-value")).toBe("67");
    fireEvent.click(within(realFps as HTMLElement).getByText("D-pad right"));
    expect(onConfigUpdate).toHaveBeenLastCalledWith({
      frame_generation_enabled: false,
    });
  });

  test("Partitioned shows a Real FPS Limit below what 5x fills as it applies, with the rest unfilled", () => {
    window.SP_REACT = React;
    const onConfigUpdate = vi.fn(async () => undefined);
    const { container } = render(
      <FpsMultiplierControl
        config={{
          ...getDefaults(),
          adaptive: false,
          multiplier: 5,
          partitioned_real_fps: 60,
          base_fps_cap: 20,
        }}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    // The Renderer runs 20 real at 5x, 100 of 120 Hz, so the bar leaves 20 unfilled.
    const realFps = screen
      .getByText("Real FPS (20 · 5x)")
      .closest<HTMLElement>('[data-slider-field="true"]');
    expect(
      within(realFps as HTMLElement).getByText(
        "Real FPS Limit (20 FPS) is lower and applies instead.",
      ),
    ).toBeTruthy();
    expect(within(realFps as HTMLElement).getByText("20 real")).toBeTruthy();
    expect(
      within(realFps as HTMLElement).getByText("80 generated"),
    ).toBeTruthy();
    expect(
      [
        ...container.querySelectorAll<HTMLElement>(
          "[data-mako-partitioned-piece]",
        ),
      ].map((piece) => [
        piece.getAttribute("data-mako-partitioned-piece"),
        Number(piece.style.flexGrow),
      ]),
    ).toEqual([
      ["real", 20],
      ["slot-1", 20],
      ["slot-2", 20],
      ["slot-3", 20],
      ["slot-4", 20],
      ["unfilled", 20],
    ]);
    // The first stop is the limit's stop, so D-pad right pauses.
    expect(realFps?.getAttribute("data-max")).toBe("2");
    expect(realFps?.getAttribute("data-value")).toBe("1");
    fireEvent.click(within(realFps as HTMLElement).getByText("D-pad right"));
    expect(onConfigUpdate).toHaveBeenLastCalledWith({
      frame_generation_enabled: false,
    });
  });

  test("Partitioned's slider steps one FPS up to a Real FPS Limit, and the next step pauses", () => {
    window.SP_REACT = React;
    const onConfigUpdate = vi.fn(async () => undefined);
    const config = {
      ...getDefaults(),
      adaptive: false,
      multiplier: 3,
      partitioned_real_fps: 40,
      base_fps_cap: 47,
    };
    const { rerender } = render(
      <FpsMultiplierControl
        config={config}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    const realFps = screen
      .getByText("Real FPS (40 · 3x)")
      .closest<HTMLElement>('[data-slider-field="true"]');
    fireEvent.click(within(realFps as HTMLElement).getByText("D-pad right"));
    expect(onConfigUpdate).toHaveBeenLastCalledWith({
      frame_generation_enabled: true,
      partitioned_real_fps: 41,
      multiplier: 3,
      dynamic_cadence_recovery: false,
    });
    // From the limit the next step pauses, and one back resumes there.
    rerender(
      <FpsMultiplierControl
        config={{ ...config, partitioned_real_fps: 47 }}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    const atLimit = screen
      .getByText("Real FPS (47 · 2.6x)")
      .closest<HTMLElement>('[data-slider-field="true"]');
    fireEvent.click(within(atLimit as HTMLElement).getByText("D-pad right"));
    expect(onConfigUpdate).toHaveBeenLastCalledWith({
      frame_generation_enabled: false,
    });
    rerender(
      <FpsMultiplierControl
        config={{
          ...config,
          partitioned_real_fps: 47,
          frame_generation_enabled: false,
        }}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={onConfigUpdate}
      />,
    );
    expect(
      screen
        .getByText("Real FPS (Paused)")
        .closest<HTMLElement>('[data-slider-field="true"]')
        ?.getAttribute("data-value"),
    ).toBe("25");
  });

  test("turning Steady Base Cap off explicitly keeps Recovery disabled", () => {
    window.SP_REACT = React;
    const onConfigUpdate = vi.fn(async () => undefined);

    render(
      <FpsMultiplierControl
        config={{
          ...getDefaults(),
          adaptive: true,
          adaptive_auto_base_fps_cap: true,
          dynamic_cadence_recovery: false,
        }}
        onConfigChange={vi.fn(async () => undefined)}
        onConfigUpdate={onConfigUpdate}
      />,
    );

    fireEvent.click(screen.getByText("Steady Base Cap (45 FPS)"));
    expect(onConfigUpdate).toHaveBeenCalledWith({
      adaptive_auto_base_fps_cap: false,
      dynamic_cadence_recovery: false,
    });
  });
});
