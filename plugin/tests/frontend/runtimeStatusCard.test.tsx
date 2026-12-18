import React from "react";
import { cleanup, render, screen } from "@testing-library/react";
import { afterEach, describe, expect, test, vi } from "vitest";

vi.mock("@decky/ui", () => ({
  PanelSectionRow: ({ children }: { children: React.ReactNode }) => (
    <div>{children}</div>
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

import { RuntimeStatusCard } from "../../src/components/RuntimeStatusCard";
import {
  getDefaults,
  type ConfigurationData,
} from "../../src/config/configSchema";
import { EMPTY_RUNTIME_SCALING_UI_STATE } from "../../src/utils/runtimeScalingUtils";

afterEach(cleanup);

describe("authoritative live status", () => {
  test("reports unavailable headroom and capacity floors without claiming a hard cap", () => {
    window.SP_REACT = React;
    const state = {
      ...EMPTY_RUNTIME_SCALING_UI_STATE,
      hasContext: true,
      frameGenerationEnabled: true,
      gpuHeadroomPercent: 15,
      gpuHeadroomState: "telemetry-unavailable",
    };
    const view = render(<RuntimeStatusCard runtimeState={state} />);
    expect(screen.getByText(/waiting for supported GPU readings/)).toBeTruthy();
    for (const gpuHeadroomState of [
      "unavailable",
      "telemetry-unavailable",
      "frame-rate-floor",
    ]) {
      view.rerender(
        <RuntimeStatusCard
          activeConfig={{ ...getDefaults(), gpu_headroom_percent: 15 }}
          runtimeState={{
            ...state,
            frameGenerationEnabled: false,
            gpuHeadroomState,
          }}
        />,
      );
      expect(screen.queryByText(/GPU Headroom/)).toBeNull();
    }
    view.rerender(
      <RuntimeStatusCard
        runtimeState={{ ...state, gpuHeadroomState: "frame-rate-floor" }}
      />,
    );
    expect(screen.queryByText(/waiting for supported GPU readings/)).toBeNull();
    expect(screen.getByText(/reached the real-frame floor/)).toBeTruthy();
    view.rerender(
      <RuntimeStatusCard runtimeState={{ ...state, gpuHeadroomPercent: 0 }} />,
    );
    expect(screen.queryByText(/GPU Headroom/)).toBeNull();
    view.rerender(
      <RuntimeStatusCard
        activeConfig={{ ...getDefaults(), gpu_headroom_percent: 15 }}
        runtimeState={{
          ...state,
          gpuHeadroomPercent: 0,
          gpuHeadroomState: "unavailable",
        }}
      />,
    );
    expect(screen.getByText(/waiting for supported GPU readings/)).toBeTruthy();
  });

  test("shows applied Frame Generation and scaling despite disabled saved settings", () => {
    window.SP_REACT = React;
    const { container } = render(
      <RuntimeStatusCard
        activeConfig={{
          frame_generation_provisioned: false,
          frame_generation_enabled: false,
          scaling_enabled: false,
        }}
        runtimeState={{
          ...EMPTY_RUNTIME_SCALING_UI_STATE,
          hasContext: true,
          phase: "active",
          frameGenerationActive: true,
          frameGenerationEnabled: true,
          frameGenerationMode: "adaptive",
          frameGenerationModel: "lsfg-performance",
          frameGenerationAdaptiveStyle: "fractional",
          frameGenerationTargetFps: 120,
          frameGenerationMultiplier: 3,
          frameGenerationPending: true,
          scalingActive: true,
          scalingEnabled: true,
          sourceWidth: 960,
          sourceHeight: 540,
          presentationWidth: 1440,
          presentationHeight: 810,
          gamescopeTargetWidth: 1280,
          gamescopeTargetHeight: 720,
          requestedMethod: "ls1",
          activeMethod: "mako",
          effectiveFactor: 1.5,
          requestedFactor: 2,
          constraintReason: "variable-surface-memory-budget",
          pipeline: "pre-frame-generation",
          supersamplingActive: true,
          fallbackReason: "translator unavailable",
          scalingPending: true,
        }}
      />,
    );

    expect(screen.getByText("MAKO is active")).toBeTruthy();
    expect(
      screen
        .getByLabelText("Live Status")
        .closest('[data-mako-section-tail="true"]'),
    ).toBeTruthy();
    expect(
      container.querySelector(
        '[data-mako-live-status-grid="compact-two-column"]',
      ),
    ).toBeTruthy();
    expect(screen.getByText("Mode")).toBeTruthy();
    expect(screen.getByText("Adaptive")).toBeTruthy();
    expect(screen.getByText("Style")).toBeTruthy();
    expect(screen.getByText("Fractional")).toBeTruthy();
    expect(screen.getByText("Target")).toBeTruthy();
    expect(screen.getByText("120 FPS")).toBeTruthy();
    expect(screen.getByText("Max factor")).toBeTruthy();
    expect(screen.getByText("3×")).toBeTruthy();
    expect(screen.getAllByText("Model")[0]).toBeTruthy();
    expect(screen.getByText("LSFG 3.1 P")).toBeTruthy();
    expect(screen.getByText("MAKO Scaler")).toBeTruthy();
    expect(screen.getByText("Input")).toBeTruthy();
    expect(screen.getByText("960 × 540")).toBeTruthy();
    expect(screen.getByText("Render")).toBeTruthy();
    expect(screen.getByText("1440 × 810")).toBeTruthy();
    expect(screen.getByText("Display")).toBeTruthy();
    expect(screen.getByText("1280 × 720")).toBeTruthy();
    expect(screen.queryByText(/→/)).toBeNull();
    expect(screen.getByText("1.50×")).toBeTruthy();
    expect(screen.getByText("Factor")).toBeTruthy();
    const footer = container.querySelector(
      '[data-mako-live-status-footer="true"]',
    );
    expect(footer).toBeTruthy();
    expect(
      container
        .querySelector('[data-mako-live-status-grid="compact-two-column"]')
        ?.contains(footer),
    ).toBe(false);
    container
      .querySelectorAll('[data-mako-live-status-detail="true"]')
      .forEach((detail) => {
        expect((detail as HTMLElement).style.gridTemplateColumns).toBe(
          "minmax(0, 0.8fr) minmax(0, 1.2fr)",
        );
      });
    expect(screen.queryByText(/Upscaling runs/)).toBeNull();
    expect(screen.getByText("Quality Supersampling active.")).toBeTruthy();
    expect(
      screen.getByText(
        "Requested 2.00×; limited to 1.50× by this GPU's memory safety limit.",
      ),
    ).toBeTruthy();
    expect(
      screen.getByText(
        "You selected LS1 Quality; MAKO is using MAKO Scaler instead.",
      ),
    ).toBeTruthy();
    expect(
      screen.getByText("A saved change is still applying or needs a restart."),
    ).toBeTruthy();
    const noticeList = container.querySelector(
      '[data-mako-live-status-notice-list="true"]',
    ) as HTMLElement | null;
    expect(noticeList).toBeTruthy();
    expect(noticeList?.style.listStyleType).toBe("disc");
    expect(screen.getAllByRole("listitem")).toHaveLength(5);
  });

  test("names a multiplier that waits for a game restart", () => {
    window.SP_REACT = React;
    const waiting = {
      ...EMPTY_RUNTIME_SCALING_UI_STATE,
      hasContext: true,
      frameGenerationEnabled: true,
      frameGenerationMode: "fixed" as const,
      frameGenerationMultiplier: 4,
      frameGenerationPolicyPending: {
        adaptive: false,
        multiplier: 5,
        partitioned_real_fps: 0,
      },
    };
    const view = render(<RuntimeStatusCard runtimeState={waiting} />);
    expect(
      screen.getByText(
        "Fixed 5× starts after a game restart. Set the highest multiplier you want before launch to switch live.",
      ),
    ).toBeTruthy();
    expect(
      screen.queryByText("A saved change is still applying or needs a restart."),
    ).toBeNull();
    view.rerender(
      <RuntimeStatusCard
        runtimeState={{
          ...waiting,
          frameGenerationPolicyPending: {
            adaptive: true,
            multiplier: 5,
            partitioned_real_fps: 0,
          },
        }}
      />,
    );
    expect(
      screen.getByText(/^Adaptive up to 5× starts after a game restart\./),
    ).toBeTruthy();
    // A waiting Partitioned split names its Real FPS: a lower one needs the higher multiplier.
    view.rerender(
      <RuntimeStatusCard
        runtimeState={{
          ...waiting,
          frameGenerationMode: "partitioned",
          frameGenerationRealFps: 60,
          frameGenerationPolicyPending: {
            adaptive: false,
            multiplier: 4,
            partitioned_real_fps: 30,
          },
        }}
      />,
    );
    expect(
      screen.getByText(
        "Partitioned 30 FPS at 4× starts after a game restart. Choose the lowest Real FPS you plan to use before launch to switch live.",
      ),
    ).toBeTruthy();
    expect(screen.queryByText(/^Fixed 4×/)).toBeNull();
  });

  test("shows the running Partitioned ratio and falls back to the ceiling without a rate", () => {
    window.SP_REACT = React;
    const state = {
      ...EMPTY_RUNTIME_SCALING_UI_STATE,
      hasContext: true,
      frameGenerationActive: true,
      frameGenerationEnabled: true,
      frameGenerationMode: "partitioned" as const,
      frameGenerationRealFps: 50,
      frameGenerationMultiplier: 3,
      displayRefreshHz: 120,
    };
    const view = render(<RuntimeStatusCard runtimeState={state} />);
    expect(screen.getByText("Partitioned")).toBeTruthy();
    expect(screen.queryByText("Fixed")).toBeNull();
    expect(screen.getByText("Real FPS")).toBeTruthy();
    expect(screen.getByText("50 FPS")).toBeTruthy();
    expect(screen.getByText("Factor")).toBeTruthy();
    expect(screen.getByText("2.4×")).toBeTruthy();
    expect(screen.queryByText("Max factor")).toBeNull();
    expect(screen.queryByText("3×")).toBeNull();

    view.rerender(
      <RuntimeStatusCard runtimeState={{ ...state, partitionedOutputLimitFps: 90 }} />,
    );
    expect(screen.getByText("1.8×")).toBeTruthy();
    view.rerender(
      <RuntimeStatusCard runtimeState={{ ...state, displayRefreshHz: null }} />,
    );
    expect(screen.getByText("Max factor")).toBeTruthy();
    expect(screen.queryByText("Factor")).toBeNull();
    expect(screen.getByText("3×")).toBeTruthy();
  });

  test("combines the fixed menu policy and restart notice in the shared footer", () => {
    window.SP_REACT = React;
    const { container } = render(
      <RuntimeStatusCard
        runtimeState={{
          ...EMPTY_RUNTIME_SCALING_UI_STATE,
          hasContext: true,
          frameGenerationEnabled: true,
          frameGenerationPending: true,
        }}
      />,
    );

    const pendingNotice = screen.getByText(
      "A saved change is still applying or needs a restart.",
    );
    const footer = pendingNotice.closest(
      '[data-mako-live-status-footer="true"]',
    );
    expect(footer).toBeTruthy();
    expect(
      container
        .querySelector('[data-mako-live-status-grid="compact-two-column"]')
        ?.contains(footer),
    ).toBe(false);
    expect(screen.getByRole("list")).toBeTruthy();
    expect(screen.getAllByRole("listitem")).toHaveLength(2);
  });

  test("always places the Frame Generation menu policy in the shared footer", () => {
    window.SP_REACT = React;
    const { container } = render(
      <RuntimeStatusCard
        runtimeState={{
          ...EMPTY_RUNTIME_SCALING_UI_STATE,
          hasContext: true,
          frameGenerationActive: true,
          frameGenerationEnabled: true,
          frameGenerationMode: "fixed",
          frameGenerationMultiplier: 2,
        }}
      />,
    );

    const menuNotice = screen.getByText(
      "Frame Generation is disabled while a Steam or Decky menu is open.",
    );
    const footer = menuNotice.closest('[data-mako-live-status-footer="true"]');
    expect(footer).toBeTruthy();
    expect(
      container
        .querySelector('[data-mako-live-status-grid="compact-two-column"]')
        ?.contains(footer),
    ).toBe(false);
    expect(screen.queryByText(/not currently generating frames/)).toBeNull();
    expect(screen.getByText("Fixed")).toBeTruthy();
    expect(screen.getByText("2×")).toBeTruthy();
    expect(screen.queryByRole("list")).toBeNull();
  });

  test("keeps the compact output resolution unchanged without supersampling", () => {
    window.SP_REACT = React;
    render(
      <RuntimeStatusCard
        runtimeState={{
          ...EMPTY_RUNTIME_SCALING_UI_STATE,
          hasContext: true,
          scalingActive: true,
          scalingEnabled: true,
          sourceWidth: 960,
          sourceHeight: 540,
          presentationWidth: 1440,
          presentationHeight: 810,
          effectiveFactor: 1.5,
        }}
      />,
    );

    expect(screen.getByText("1440 × 810")).toBeTruthy();
    expect(screen.queryByText(/1440 × 810 →/)).toBeNull();
  });

  test.each([
    [true, null, "SMAA anti-aliasing active."],
    [
      false,
      "hdr-output",
      "Anti-aliasing is off for HDR output; MAKO Scaler runs without it.",
    ],
    [false, "setup-failed", "Anti-aliasing could not start for this game."],
  ])(
    "reports MAKO Scaler anti-aliasing (active=%s, reason=%s)",
    (antiAliasingActive, antiAliasingInactiveReason, notice) => {
      window.SP_REACT = React;
      render(
        <RuntimeStatusCard
          runtimeState={{
            ...EMPTY_RUNTIME_SCALING_UI_STATE,
            hasContext: true,
            scalingActive: true,
            scalingEnabled: true,
            activeMethod: "mako",
            antiAliasingActive,
            antiAliasingInactiveReason,
          }}
        />,
      );
      expect(screen.getByText(notice)).toBeTruthy();
    },
  );

  test("leaves a MAKO Scaler fallback to the scaling notices", () => {
    window.SP_REACT = React;
    render(
      <RuntimeStatusCard
        runtimeState={{
          ...EMPTY_RUNTIME_SCALING_UI_STATE,
          hasContext: true,
          scalingActive: true,
          scalingEnabled: true,
          requestedMethod: "mako",
          activeMethod: "native",
          antiAliasingInactiveReason: "scaler-unavailable",
        }}
      />,
    );
    expect(screen.queryByText(/Anti-aliasing/)).toBeNull();
  });

  test("uses the abbreviated LS1 Performance label in the compact live card", () => {
    window.SP_REACT = React;
    render(
      <RuntimeStatusCard
        runtimeState={{
          ...EMPTY_RUNTIME_SCALING_UI_STATE,
          hasContext: true,
          scalingActive: true,
          scalingEnabled: true,
          activeMethod: "ls1-performance",
        }}
      />,
    );

    expect(screen.getByText("LS1 Perf")).toBeTruthy();
    expect(screen.queryByText("LS1 Performance")).toBeNull();
  });

  test.each([
    ["lsfg-quality", "LSFG 3.1 Q"],
    ["lsfg-next", "LSFG Next"],
  ] as const)("names the applied %s model in the compact live card", (model, label) => {
    window.SP_REACT = React;
    render(
      <RuntimeStatusCard
        runtimeState={{
          ...EMPTY_RUNTIME_SCALING_UI_STATE,
          hasContext: true,
          phase: "active",
          frameGenerationActive: true,
          frameGenerationEnabled: true,
          frameGenerationMode: "fixed",
          frameGenerationModel: model,
          frameGenerationMultiplier: 2,
        }}
      />,
    );

    expect(screen.getByText(label)).toBeTruthy();
  });

  test("uses the abbreviated Native Resolution label in the compact live card", () => {
    window.SP_REACT = React;
    render(
      <RuntimeStatusCard
        runtimeState={{
          ...EMPTY_RUNTIME_SCALING_UI_STATE,
          hasContext: true,
          scalingActive: true,
          scalingEnabled: true,
          activeMethod: "native",
        }}
      />,
    );

    expect(screen.getByText("Native")).toBeTruthy();
    expect(screen.queryByText("Native Resolution")).toBeNull();
  });

  test.each([
    [
      "variable-surface-memory-budget",
      "The requested render resolution exceeds this GPU's memory safety limit. Lower the in-game resolution.",
    ],
    [
      "gamescope-presentation-target-no-headroom",
      "This input already fills the display target. Try Windowed mode, lower the in-game resolution, or enable Quality Supersampling.",
    ],
  ])("explains the %s scaling limit", (inactiveReason, message) => {
    window.SP_REACT = React;
    const { container } = render(
      <RuntimeStatusCard
        runtimeState={{
          ...EMPTY_RUNTIME_SCALING_UI_STATE,
          hasContext: true,
          scalingEnabled: true,
          scalingActivationSupported: true,
          inactiveReason,
        }}
      />,
    );

    expect(screen.getByText(message)).toBeTruthy();
    const footer = screen
      .getByText(message)
      .closest('[data-mako-live-status-footer="true"]');
    expect(footer).toBeTruthy();
    expect(
      container
        .querySelector('[data-mako-live-status-grid="compact-two-column"]')
        ?.contains(footer),
    ).toBe(false);
  });

  test("names the profile the Renderer applied to the running game", () => {
    window.SP_REACT = React;
    render(
      <RuntimeStatusCard
        runtimeState={{
          ...EMPTY_RUNTIME_SCALING_UI_STATE,
          hasContext: true,
          phase: "active",
          runningProfileName: "game-22330",
        }}
        profileDetails={[
          {
            profile_name: "game-22330",
            display_name: "The Elder Scrolls IV: Oblivion",
            kind: "game",
            steam_app_id: "22330",
            processes: ["Oblivion.exe"],
          },
        ]}
      />,
    );

    expect(screen.getByText("MAKO is active")).toBeTruthy();
    expect(
      screen.getByText(
        'This game is running on your "The Elder Scrolls IV: Oblivion" profile, not the one shown here, so changes here won\'t affect it.',
      ),
    ).toBeTruthy();
  });

  test("explains that missing live status does not confirm MAKO is inactive", () => {
    window.SP_REACT = React;
    render(<RuntimeStatusCard runtimeState={EMPTY_RUNTIME_SCALING_UI_STATE} />);

    expect(screen.getByText("Waiting for MAKO")).toBeTruthy();
    expect(
      screen.getByText(/Live metrics unavailable; MAKO may still work/),
    ).toBeTruthy();
    expect(
      screen.getByText(/Check Frame Generation or Scaling manually/),
    ).toBeTruthy();
  });

  test.each([
    {
      frame_generation_provisioned: false,
      frame_generation_enabled: true,
      external_vulkan_layer: "vkbasalt",
    },
    {
      frame_generation_provisioned: false,
      frame_generation_enabled: true,
      external_vulkan_layer: "none",
    },
    {
      frame_generation_provisioned: true,
      frame_generation_enabled: false,
      external_vulkan_layer: "vkbasalt",
    },
    {
      frame_generation_provisioned: true,
      frame_generation_enabled: false,
      external_vulkan_layer: "none",
    },
  ])(
    "shows explicitly disabled features without waiting, regardless of shaders: %j",
    (settings) => {
      window.SP_REACT = React;
      const config: ConfigurationData = {
        ...getDefaults(),
        ...settings,
        scaling_enabled: false,
      };
      render(
        <RuntimeStatusCard
          runtimeState={EMPTY_RUNTIME_SCALING_UI_STATE}
          activeConfig={config}
        />,
      );

      expect(screen.getByText("Off")).toBeTruthy();
      expect(
        screen.getByText(
          "Frame Generation and Scaling are off in this profile.",
        ),
      ).toBeTruthy();
      expect(screen.queryByText("Waiting for MAKO")).toBeNull();
      expect(screen.queryByText(/Live metrics unavailable/)).toBeNull();
      expect(screen.queryByText(/shaders/i)).toBeNull();
    },
  );

  test.each([
    {
      frame_generation_provisioned: true,
      frame_generation_enabled: true,
      scaling_enabled: false,
    },
    {
      frame_generation_provisioned: false,
      frame_generation_enabled: true,
      scaling_enabled: true,
    },
    {
      frame_generation_provisioned: true,
      frame_generation_enabled: false,
      scaling_enabled: true,
    },
  ])(
    "preserves the missing-telemetry message when a feature is enabled: %j",
    (config) => {
      window.SP_REACT = React;
      render(
        <RuntimeStatusCard
          runtimeState={EMPTY_RUNTIME_SCALING_UI_STATE}
          activeConfig={config}
        />,
      );

      expect(screen.getByText("Waiting for MAKO")).toBeTruthy();
      expect(
        screen.getByText(/Live metrics unavailable; MAKO may still work/),
      ).toBeTruthy();
      expect(
        screen.getByText(/Check Frame Generation or Scaling manually/),
      ).toBeTruthy();
    },
  );

  test("states when scaling is unavailable for the running surface", () => {
    window.SP_REACT = React;
    render(
      <RuntimeStatusCard
        runtimeState={{
          ...EMPTY_RUNTIME_SCALING_UI_STATE,
          hasContext: true,
          scalingEnabled: true,
          scalingActivationSupported: false,
        }}
      />,
    );

    expect(
      screen.getByText("Unavailable for this running surface."),
    ).toBeTruthy();
  });
});
