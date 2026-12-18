import React from "react";
import { cleanup, fireEvent, render, screen } from "@testing-library/react";
import { afterEach, describe, expect, test, vi } from "vitest";

vi.mock("@decky/ui", () => ({
  DialogButton: ({
    children,
    onClick,
    "aria-label": label,
  }: React.ButtonHTMLAttributes<HTMLButtonElement>) => (
    <button onClick={onClick} aria-label={label}>
      {children}
    </button>
  ),
  Navigation: { NavigateToExternalWeb: vi.fn() },
  PanelSectionRow: ({ children }: { children: React.ReactNode }) => (
    <div>{children}</div>
  ),
  Field: ({
    label,
    description,
    children,
  }: {
    label: React.ReactNode;
    description?: React.ReactNode;
    children: React.ReactNode;
  }) => (
    <div data-field-label={typeof label === "string" ? label : undefined}>
      <span>{label}</span>
      {description}
      {children}
    </div>
  ),
  Dropdown: ({
    rgOptions,
    selectedOption,
    disabled,
    onChange,
  }: {
    rgOptions: { data: string; label: React.ReactNode }[];
    selectedOption: string;
    disabled?: boolean;
    onChange: (option: { data: string; label: React.ReactNode }) => void;
  }) => (
    <div>
      <button
        data-selected={selectedOption}
        disabled={disabled}
        onClick={() => {
          const ls1 = rgOptions.find(({ data }) => data === SCALING_METHOD_LS1);
          if (ls1) onChange(ls1);
        }}
      >
        Scaling Method
      </button>
      {rgOptions.map((option) => (
        <span key={option.data}>{option.label}</span>
      ))}
    </div>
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
    min,
    max,
    step = 1,
    notchCount,
    notchTicksVisible,
    className,
    disabled,
    onChange,
  }: {
    label: React.ReactNode;
    description?: React.ReactNode;
    value: number;
    min: number;
    max: number;
    step?: number;
    notchCount?: number;
    notchTicksVisible?: boolean;
    className?: string;
    disabled?: boolean;
    onChange: (value: number) => void;
  }) => (
    <div>
      <button
        className={className}
        data-minimum={min}
        data-maximum={max}
        data-step={step}
        data-notch-count={notchCount ?? "none"}
        data-notch-ticks-visible={String(notchTicksVisible ?? false)}
        disabled={disabled}
        onClick={() => onChange(Math.min(max, value + step))}
      >
        {label}
      </button>
      {description}
    </div>
  ),
}));
vi.mock("../../src/i18n/i18n", () => ({
  default: (_key: string, fallback: string) => fallback,
}));

import { ScalingControl } from "../../src/components/ScalingControl";
import {
  SCALING_ANTI_ALIASING,
  SCALING_ENABLED,
  SCALING_FACTOR,
  SCALING_METHOD,
  SCALING_METHOD_CROSS12,
  SCALING_METHOD_CROSS12_SMAA,
  SCALING_METHOD_LS1,
  SCALING_METHOD_MAKO,
  SCALING_METHOD_NATIVE,
  SCALING_SHARPNESS,
  SCALING_SUPERSAMPLING,
  getDefaults,
} from "../../src/config/configSchema";

afterEach(cleanup);

describe("Scaling controls", () => {
  test("Anti-Alias Before Scaling belongs to MAKO Scaler and writes its own profile key", () => {
    window.SP_REACT = React;
    const onConfigChange = vi.fn(async () => undefined);
    const { rerender } = render(
      <ScalingControl
        config={{ ...getDefaults(), scaling_enabled: true }}
        onConfigChange={onConfigChange}
      />,
    );
    const toggle = screen.getByRole("button", {
      name: "Anti-Alias Before Scaling",
    });
    expect(toggle.getAttribute("data-checked")).toBe("false");
    expect(
      screen.getByText(
        /Smooths jagged edges with SMAA at the game's resolution/,
      ),
    ).toBeTruthy();
    fireEvent.click(toggle);
    expect(onConfigChange).toHaveBeenCalledWith(SCALING_ANTI_ALIASING, true);

    for (const method of [SCALING_METHOD_NATIVE, SCALING_METHOD_LS1]) {
      rerender(
        <ScalingControl
          config={{
            ...getDefaults(),
            scaling_enabled: true,
            scaling_method: method,
            scaling_anti_aliasing: true,
          }}
          onConfigChange={onConfigChange}
        />,
      );
      expect(
        screen.queryByRole("button", { name: "Anti-Alias Before Scaling" }),
      ).toBeNull();
    }

    // Ultra Performance runs MAKO Scaler whatever method is saved.
    rerender(
      <ScalingControl
        config={{
          ...getDefaults(),
          scaling_enabled: true,
          scaling_method: SCALING_METHOD_LS1,
          ultra_performance: true,
          scaling_anti_aliasing: true,
        }}
        onConfigChange={onConfigChange}
      />,
    );
    expect(
      screen
        .getByRole("button", { name: "Anti-Alias Before Scaling" })
        .getAttribute("data-checked"),
    ).toBe("true");
  });
  test.each([
    [
      SCALING_METHOD_CROSS12,
      "Cross12",
      /Cross12 reconstructs SDR 8-bit images at exact ratios/,
    ],
    [
      SCALING_METHOD_CROSS12_SMAA,
      "Cross12 + SMAA",
      /Cross12 \+ SMAA smooths edges before scaling/,
    ],
  ])(
    "keeps %s selectable without Lossless Scaling and hides sharpening",
    (method, label, tip) => {
      window.SP_REACT = React;
      const onConfigChange = vi.fn(async () => undefined);
      render(
        <ScalingControl
          losslessAvailable={false}
          config={{
            ...getDefaults(),
            scaling_enabled: true,
            scaling_method: method,
          }}
          onConfigChange={onConfigChange}
        />,
      );

      expect(screen.getByText(label)).toBeTruthy();
      expect(screen.queryByText("Scaling Sharpness (80%)")).toBeNull();
      expect(screen.getByText(tip)).toBeTruthy();
      expect(screen.getByText(/exact ratios/)).toBeTruthy();
      expect(screen.getByText(/use MAKO Scaler instead/)).toBeTruthy();
    },
  );

  test("LS1 stays selectable without Lossless Scaling and built-in scaling stays editable", () => {
    window.SP_REACT = React;
    const onConfigChange = vi.fn(async () => undefined);
    render(
      <ScalingControl
        config={{ ...getDefaults(), scaling_enabled: true }}
        onConfigChange={onConfigChange}
      />,
    );
    expect(screen.getByText("LS1 Quality")).toBeTruthy();
    expect(screen.getByText("LS1 Performance")).toBeTruthy();
    expect(screen.queryByRole("alert")).toBeNull();
    fireEvent.click(screen.getByRole("button", { name: "Scaling Method" }));
    expect(onConfigChange).toHaveBeenCalledWith(
      SCALING_METHOD,
      SCALING_METHOD_LS1,
    );
    const sharpness = screen.getByText(
      "Scaling Sharpness (80%)",
    ) as HTMLButtonElement;
    expect(sharpness.disabled).toBe(false);
    fireEvent.click(sharpness);
    expect(onConfigChange).toHaveBeenCalledWith(SCALING_SHARPNESS, 0.81);
  });
  test.each(["ls1", "ls1-performance"])(
    "warns directly above the picker while saved %s falls back to MAKO Scaler",
    (method) => {
      window.SP_REACT = React;
      const saved = {
        ...getDefaults(),
        scaling_enabled: true,
        scaling_method: method,
      };
      const onConfigChange = vi.fn(async () => undefined);
      const { container } = render(
        <ScalingControl
          config={saved}
          modelWarning={{
            missing: true,
            incompatible: false,
            untested: false,
            unverified: false,
            branchAdvice: null,
          }}
          onConfigChange={onConfigChange}
        />,
      );
      const field = container.querySelector(
        '[data-field-label="Scaling Method"]',
      )!;
      const warning = screen.getByRole("alert");
      expect(field.contains(warning)).toBe(true);
      expect(warning.getAttribute("data-mako-model-warning")).toBe("scaling");
      expect(warning.textContent).toBe(
        "Lossless Scaling was not found, so MAKO Scaler runs instead. Your LS1 choice stays saved for when it is installed.",
      );
      const picker = screen.getByRole("button", { name: "Scaling Method" });
      // The warning sits between the setting's description and its picker.
      expect(
        warning.compareDocumentPosition(picker) &
          Node.DOCUMENT_POSITION_FOLLOWING,
      ).toBeTruthy();
      expect(picker.getAttribute("data-selected")).toBe(method);
      expect((picker as HTMLButtonElement).disabled).toBe(false);
      expect(saved.scaling_method).toBe(method);
      expect(onConfigChange).not.toHaveBeenCalled();
    },
  );

  test("the master toggle hides and shows every dependent control", () => {
    window.SP_REACT = React;
    const onConfigChange = vi.fn(async () => undefined);

    const { rerender } = render(
      <ScalingControl config={getDefaults()} onConfigChange={onConfigChange} />,
    );

    const enabled = screen.getByRole("button", {
      name: "Enable Scaling (Restart) Experimental",
    });
    expect(screen.getByText("(Restart)")).toBeTruthy();
    expect(
      screen
        .getByText("Experimental")
        .getAttribute("data-mako-experimental-badge"),
    ).toBe("true");
    expect(enabled.getAttribute("data-checked")).toBe("false");
    expect(enabled.getAttribute("data-bottom-separator")).toBe("none");
    expect(screen.queryByText("Scale Factor (1.5x)")).toBeNull();
    expect(screen.queryByText("Quality Supersampling")).toBeNull();
    expect(screen.queryByText("Scaling Sharpness (80%)")).toBeNull();
    expect(screen.queryByRole("button", { name: "Scaling Method" })).toBeNull();
    expect(screen.queryByText("MAKO Scaler")).toBeNull();

    fireEvent.click(enabled);
    expect(onConfigChange).toHaveBeenCalledWith(SCALING_ENABLED, true);

    rerender(
      <ScalingControl
        config={{
          ...getDefaults(),
          scaling_enabled: true,
          scaling_method: SCALING_METHOD_MAKO,
        }}
        onConfigChange={onConfigChange}
      />,
    );

    const factor = screen.getByText("Scale Factor (1.5x)");
    expect(
      screen
        .getByRole("button", {
          name: "Enable Scaling (Restart) Experimental",
        })
        .getAttribute("data-bottom-separator"),
    ).toBe("default");
    expect(screen.getByText("Quality Supersampling")).toBeTruthy();
    const sharpness = screen.getByText("Scaling Sharpness (80%)");
    const method = screen.getByRole("button", { name: "Scaling Method" });
    expect((factor as HTMLButtonElement).disabled).toBe(false);
    expect((sharpness as HTMLButtonElement).disabled).toBe(false);
    expect((method as HTMLButtonElement).disabled).toBe(false);
    expect(factor.getAttribute("data-minimum")).toBe("1");
    expect(factor.getAttribute("data-maximum")).toBe("2");
    expect(factor.getAttribute("data-step")).toBe("0.1");
    expect(factor.getAttribute("data-notch-count")).toBe("11");
    expect(factor.getAttribute("data-notch-ticks-visible")).toBe("true");
    expect(screen.getByText("MAKO Scaler")).toBeTruthy();
    expect(screen.getByText("Native Resolution")).toBeTruthy();
    expect(screen.getByText("LS1 Quality")).toBeTruthy();
    expect(screen.getByText("LS1 Performance")).toBeTruthy();
    expect(
      screen.getByText(
        /If the game sets window size, lower its resolution in-game first/,
      ),
    ).toBeTruthy();
    expect(
      screen.getByText(/With fixed output, MAKO requests a smaller game image/),
    ).toBeTruthy();
    expect(screen.queryByText(/guarded game-owned recreation/)).toBeNull();
    expect(
      screen.getByText(/MAKO: 0–100% of its 3x sharpening baseline/),
    ).toBeTruthy();
    expect(screen.queryByText(/private scaler rebuild/)).toBeNull();
    expect(
      screen.getByText(
        /Enable before launch for Lossless Scaling or MAKO Scaler/,
      ),
    ).toBeTruthy();
    expect(
      screen.queryByText(/Leave Scaling off when you do not need it/),
    ).toBeNull();
    expect(
      screen.getByText(
        "Choose the scaling model. You can change it while the game is running.",
      ),
    ).toBeTruthy();
    expect(
      screen.getByText(/How scaling works:/).closest('[data-tone="info"]'),
    ).toBeTruthy();
    expect(screen.getByText(/Steam Machine: 3840 × 2160/)).toBeTruthy();
    expect(screen.queryByText(/\/ 4K/)).toBeNull();
    expect(screen.getByText(/480p, 720p, or more/)).toBeTruthy();
    expect(screen.queryByText(/higher on Steam Machine/)).toBeNull();
    expect(screen.getAllByText(/640×360 → 1280×720/).length).toBeGreaterThan(0);
    expect(
      screen.getByText(
        /Reducing the resolution of the game and scaling it back can substantially increase performance/,
      ),
    ).toBeTruthy();
    expect(screen.queryByText(/scale from 2K to 4K/)).toBeNull();

    rerender(
      <ScalingControl
        config={{
          ...getDefaults(),
          scaling_enabled: true,
          scaling_method: SCALING_METHOD_NATIVE,
        }}
        onConfigChange={onConfigChange}
      />,
    );
    expect(screen.getByRole("button", { name: "Scaling Method" })).toBeTruthy();
    expect(screen.getByText("Scale Factor (1.5x)")).toBeTruthy();
    expect(screen.queryByText("Scaling Sharpness (80%)")).toBeNull();
  });

  test("limits the factor to live display geometry until supersampling is enabled", () => {
    window.SP_REACT = React;
    const onConfigChange = vi.fn(async () => undefined);
    const ordinaryConfig = {
      ...getDefaults(),
      scaling_enabled: true,
      scaling_factor: 1.8,
      scaling_supersampling: false,
    };
    const { rerender } = render(
      <ScalingControl
        config={ordinaryConfig}
        runtimeFactorCeiling={4 / 3}
        onConfigChange={onConfigChange}
      />,
    );

    const limited = screen.getByText("Scale Factor (1.3x display limit)");
    expect(limited.getAttribute("data-maximum")).toBe("1.3");
    expect(limited.getAttribute("data-notch-count")).toBe("4");
    fireEvent.click(
      screen.getByRole("button", {
        name: "Quality Supersampling",
      }),
    );
    expect(onConfigChange).toHaveBeenCalledWith(SCALING_SUPERSAMPLING, true);

    rerender(
      <ScalingControl
        config={{ ...ordinaryConfig, scaling_supersampling: true }}
        runtimeFactorCeiling={4 / 3}
        onConfigChange={onConfigChange}
      />,
    );
    const expanded = screen.getByText("Scale Factor (1.8x)");
    expect(expanded.getAttribute("data-maximum")).toBe("2");
    expect(
      screen.getByText(/MAKO may exceed an applicable Gamescope output limit/),
    ).toBeTruthy();
  });

  test("disables a factor with no display headroom and explains the alternatives", () => {
    window.SP_REACT = React;

    render(
      <ScalingControl
        config={{
          ...getDefaults(),
          scaling_enabled: true,
          scaling_factor: 1.5,
          scaling_supersampling: false,
        }}
        runtimeFactorCeiling={1}
        onConfigChange={vi.fn(async () => undefined)}
      />,
    );

    const factor = screen.getByText("Scale Factor (1.0x display limit)");
    expect((factor as HTMLButtonElement).disabled).toBe(true);
    expect(factor.getAttribute("data-notch-count")).toBe("3");
    expect(
      screen.getByText(
        "This input already fills the display target. Try Windowed mode, lower the in-game resolution, or enable Quality Supersampling.",
      ),
    ).toBeTruthy();
  });

  test("keeps pre-game choices saved and only clamps their live presentation", () => {
    window.SP_REACT = React;
    const onConfigChange = vi.fn(async () => undefined);
    const config = {
      ...getDefaults(),
      scaling_enabled: true,
      scaling_factor: 1.8,
      scaling_supersampling: false,
    };
    const { rerender } = render(
      <ScalingControl config={config} onConfigChange={onConfigChange} />,
    );

    expect(screen.getByText("Scale Factor (1.8x)")).toBeTruthy();
    expect(onConfigChange).not.toHaveBeenCalled();

    rerender(
      <ScalingControl
        config={config}
        runtimeFactorCeiling={1.2}
        onConfigChange={onConfigChange}
      />,
    );
    expect(screen.getByText("Scale Factor (1.2x display limit)")).toBeTruthy();
    expect(onConfigChange).not.toHaveBeenCalled();
  });

  test("shows Ultra Performance's effective scaler as locked", () => {
    window.SP_REACT = React;
    render(
      <ScalingControl
        config={{
          ...getDefaults(),
          frame_generation_model: "lossless-scaling",
          scaling_enabled: true,
          scaling_method: SCALING_METHOD_LS1,
          ultra_performance: true,
        }}
        onConfigChange={vi.fn(async () => undefined)}
      />,
    );

    const method = screen.getByRole("button", { name: "Scaling Method" });
    expect(method.getAttribute("data-selected")).toBe(SCALING_METHOD_MAKO);
    expect((method as HTMLButtonElement).disabled).toBe(true);
  });

  test("locks MAKO Scaler under Ultra Performance with MAKO FG", () => {
    window.SP_REACT = React;
    render(
      <ScalingControl
        config={{
          ...getDefaults(),
          frame_generation_model: "mako-fg",
          scaling_enabled: true,
          scaling_method: SCALING_METHOD_LS1,
          ultra_performance: true,
        }}
        onConfigChange={vi.fn(async () => undefined)}
      />,
    );

    const method = screen.getByRole("button", { name: "Scaling Method" });
    expect(method.getAttribute("data-selected")).toBe(SCALING_METHOD_MAKO);
    expect((method as HTMLButtonElement).disabled).toBe(true);
  });

  test("explains that an offscreen window blocks both scaling and generation", () => {
    window.SP_REACT = React;
    render(
      <ScalingControl
        config={{
          ...getDefaults(),
          scaling_enabled: true,
          scaling_method: SCALING_METHOD_MAKO,
        }}
        runtimeActivationSupported={false}
        runtimeInactiveReason="offscreen-x11-window"
        onConfigChange={vi.fn(async () => undefined)}
      />,
    );
    expect(screen.getByText(/The game is rendering offscreen/)).toBeTruthy();
    expect(screen.queryByText(/Frame Generation remains available/)).toBeNull();
  });

  test("replaces scaling guidance with the running-surface warning", () => {
    window.SP_REACT = React;

    const { container } = render(
      <ScalingControl
        config={{
          ...getDefaults(),
          scaling_enabled: true,
          scaling_method: SCALING_METHOD_MAKO,
        }}
        runtimeActivationSupported={false}
        runtimeInactiveReason="gamescope-wsi-surface-unproven"
        onConfigChange={vi.fn(async () => undefined)}
      />,
    );

    const warning = screen.getByText(
      "This running surface does not support MAKO scaling. Quality Supersampling, Scale Factor, Sharpness, and anti-aliasing are locked until a supported surface is detected. Frame Generation remains available.",
    );
    expect(warning.closest('[data-tone="warning"]')).toBeTruthy();
    expect(warning.closest('[data-field-label="Scaling Method"]')).toBeTruthy();
    expect(screen.queryByText(/How scaling works:/)).toBeNull();
    expect(
      (
        screen.getByRole("button", {
          name: "Quality Supersampling",
        }) as HTMLButtonElement
      ).disabled,
    ).toBe(true);
    expect(
      (screen.getByText("Scale Factor (1.5x)") as HTMLButtonElement).disabled,
    ).toBe(true);
    expect(
      (screen.getByText("Scaling Sharpness (80%)") as HTMLButtonElement)
        .disabled,
    ).toBe(true);
    expect(
      (
        screen.getByRole("button", {
          name: "Scaling Method",
        }) as HTMLButtonElement
      ).disabled,
    ).toBe(false);
    expect(
      container.querySelectorAll(".MAKO_ScalingUnavailableControl"),
    ).toHaveLength(4);
  });

  test("writes only the selected scaling field when combined with frame generation", () => {
    window.SP_REACT = React;
    const onConfigChange = vi.fn(async () => undefined);

    render(
      <ScalingControl
        config={{
          ...getDefaults(),
          scaling_enabled: true,
          scaling_method: SCALING_METHOD_MAKO,
          scaling_factor: 1.5,
          scaling_sharpness: 0.5,
          frame_generation_enabled: true,
          adaptive: true,
        }}
        onConfigChange={onConfigChange}
      />,
    );

    fireEvent.click(screen.getByText("Scale Factor (1.5x)"));
    fireEvent.click(screen.getByText("Scaling Sharpness (50%)"));
    fireEvent.click(screen.getByRole("button", { name: "Scaling Method" }));

    expect(onConfigChange.mock.calls).toEqual([
      [SCALING_FACTOR, 1.6],
      [SCALING_SHARPNESS, 0.51],
      [SCALING_METHOD, SCALING_METHOD_LS1],
    ]);
    expect(onConfigChange).not.toHaveBeenCalledWith(
      "frame_generation_enabled",
      expect.anything(),
    );
    expect(onConfigChange).not.toHaveBeenCalledWith(
      "adaptive",
      expect.anything(),
    );
  });

  test("honours an explicit control lock without reporting a surface limitation", () => {
    window.SP_REACT = React;

    const { container } = render(
      <ScalingControl
        config={{
          ...getDefaults(),
          scaling_enabled: true,
          scaling_method: SCALING_METHOD_MAKO,
        }}
        disabled
        onConfigChange={vi.fn(async () => undefined)}
      />,
    );

    expect(
      (
        screen.getByRole("button", {
          name: "Enable Scaling (Restart) Experimental",
        }) as HTMLButtonElement
      ).disabled,
    ).toBe(true);
    expect(
      (screen.getByText("Scale Factor (1.5x)") as HTMLButtonElement).disabled,
    ).toBe(true);
    expect(
      (screen.getByText("Scaling Sharpness (80%)") as HTMLButtonElement)
        .disabled,
    ).toBe(true);
    expect(
      container.querySelectorAll(".MAKO_ScalingUnavailableControl"),
    ).toHaveLength(0);
  });
});
