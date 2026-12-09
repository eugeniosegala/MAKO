import React from "react";
import { cleanup, render, screen } from "@testing-library/react";
import { afterEach, describe, expect, test, vi } from "vitest";

vi.mock("@decky/ui", () => ({
  PanelSectionRow: ({ children }: { children: React.ReactNode }) => (
    <div>{children}</div>
  ),
  Spinner: () => <span />,
}));

import {
  MakoButtonTheme,
  MakoExperimentalBadge,
  MakoExperimentalSettingLabel,
  MakoInlineTip,
  MakoReleaseIdentity,
  MakoRestartLabel,
  MakoRevealed,
  MakoSectionHeader,
  MakoSectionTail,
  makoDialogButtonStyle,
} from "../../src/components/MakoUi";

afterEach(cleanup);

describe("MAKO revealed rows", () => {
  test("tints and indents rows another setting reveals, nesting for a second level", () => {
    window.SP_REACT = React;
    render(
      <MakoRevealed>
        <div>Child option</div>
        <MakoRevealed>
          <div>Grandchild option</div>
        </MakoRevealed>
      </MakoRevealed>,
    );
    const outer = screen.getByText("Child option").parentElement as HTMLElement;
    expect(outer.getAttribute("data-mako-revealed")).toBe("true");
    expect(outer.style.borderLeft).toBe("3px solid rgba(131, 191, 240, 0.6)");
    expect(outer.style.paddingLeft).toBe("10px");
    const inner = screen.getByText("Grandchild option").parentElement as HTMLElement;
    expect(inner.getAttribute("data-mako-revealed")).toBe("true");
    expect(inner.parentElement).toBe(outer);
  });
});

describe("MAKO release identity", () => {
  test("renders the version and codename at half opacity", () => {
    window.SP_REACT = React;

    render(<MakoReleaseIdentity version="2.1.0" codename="Abyss Ascending" />);

    const identity = screen.getByLabelText(
      "Current release: MAKO Decky v2.1.0, Abyss Ascending",
    );
    expect(identity.style.opacity).toBe("0.5");
    expect(screen.getByText("abyss-ascending")).toBeTruthy();
  });
});

describe("MAKO section headers", () => {
  test("centers the title above the solid dense-purple four-pixel divider", () => {
    window.SP_REACT = React;

    render(<MakoSectionHeader>Spatial Scaling</MakoSectionHeader>);

    const heading = screen.getByText("Spatial Scaling");
    expect(heading.style.textAlign).toBe("center");
    expect(heading.style.borderBottom).toBe("4px solid rgb(85, 56, 120)");
    expect(heading.style.borderImage).toBe("");
    expect(heading.parentElement?.style.marginTop).toBe("26px");
  });

  test("adds the standard trailing space after custom section content", () => {
    window.SP_REACT = React;

    const { container } = render(
      <MakoSectionTail>
        <div>Custom section content</div>
      </MakoSectionTail>,
    );

    const tail = container.querySelector<HTMLElement>(
      '[data-mako-section-tail="true"]',
    );
    expect(tail?.style.paddingBottom).toBe("12px");
  });
});

describe("MAKO restart labels", () => {
  test("renders only the translated parenthetical marker at a smaller size", () => {
    const { container, rerender } = render(
      <MakoRestartLabel label="Enable Scaling (Restart)" />,
    );

    const marker = screen.getByText("(Restart)");
    expect(marker.getAttribute("data-mako-restart-marker")).toBe("true");
    expect(marker.style.fontSize).toBe("0.72em");
    expect(container.textContent).toBe("Enable Scaling (Restart)");

    rerender(<MakoRestartLabel label="スケーリング（再起動）" />);
    expect(screen.getByText("（再起動）").style.fontSize).toBe("0.72em");
    expect(container.textContent).toBe("スケーリング（再起動）");
  });

  test("leaves a label without a trailing marker unchanged", () => {
    const { container } = render(<MakoRestartLabel label="Flow Scale" />);

    expect(container.textContent).toBe("Flow Scale");
    expect(
      container.querySelector('[data-mako-restart-marker="true"]'),
    ).toBeNull();
  });
});

describe("MAKO experimental badges", () => {
  test("renders a compact non-warning status marker", () => {
    render(<MakoExperimentalBadge label="Experimental" />);

    const badge = screen.getByText("Experimental");
    expect(badge.getAttribute("data-mako-experimental-badge")).toBe("true");
    expect(badge.style.textTransform).toBe("uppercase");
    expect(badge.style.borderRadius).toBe("999px");
  });

  test("places the badge below the complete restart-bound label", () => {
    const { container } = render(
      <MakoExperimentalSettingLabel
        label="Enable Scaling (Restart)"
        badgeLabel="Experimental"
      />,
    );

    const settingLabel = container.querySelector<HTMLElement>(
      '[data-mako-experimental-setting-label="true"]',
    );
    expect(settingLabel?.style.flexDirection).toBe("column");
    expect(settingLabel?.style.alignItems).toBe("flex-start");
    expect(settingLabel?.style.rowGap).toBe("4px");
    expect(settingLabel?.children[0]?.textContent).toBe(
      "Enable Scaling (Restart)",
    );
    expect(settingLabel?.children[1]?.textContent).toBe("Experimental");
  });
});

describe("MAKO button theme", () => {
  test("matches dialog-button hover and focus to each button palette", () => {
    window.SP_REACT = React;

    const { container } = render(<MakoButtonTheme />);
    const theme = container.querySelector("style")?.textContent;

    expect(theme).toContain(".Mako_DialogButton:not(.disabled)");
    expect(theme).toContain(".Mako_DialogButton--danger:not(.disabled)");
    expect(theme).toContain("#0d6875");
    expect(theme).toContain("#913852");
    expect(theme).toContain("outline: 2px solid #52d5e8");
    expect(theme).toContain(".Mako_BrandButton--danger button:focus");
    expect(theme).toContain("outline: 2px solid #e36a79");
    expect(makoDialogButtonStyle(true).outline).toBe("2px solid #52d5e8");
    expect(makoDialogButtonStyle(true, "danger").outline).toBe(
      "2px solid #e36a79",
    );
  });
});

describe("MAKO inline tips", () => {
  test("uses the blue information treatment by default", () => {
    render(<MakoInlineTip>Performance context</MakoInlineTip>);

    const info = screen.getByRole("note");
    expect(info.getAttribute("data-tone")).toBe("info");
    expect(info.style.borderLeft).toContain("131, 191, 240");
    expect(info.style.background).toContain("24, 67, 94");
  });

  test("uses the orange warning treatment when requested", () => {
    render(
      <MakoInlineTip tone="warning">
        This option adds runtime overhead
      </MakoInlineTip>,
    );

    const warning = screen.getByRole("note");
    expect(warning.getAttribute("data-tone")).toBe("warning");
    expect(warning.style.borderLeft).toContain("244, 162, 89");
    expect(warning.style.background).toContain("104, 59, 19");
  });
});
