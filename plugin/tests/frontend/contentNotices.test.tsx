import React from "react";
import { cleanup, fireEvent, render, screen } from "@testing-library/react";
import { afterEach, beforeEach, describe, expect, test, vi } from "vitest";

vi.mock("@decky/ui", () => ({
  Navigation: { NavigateToExternalWeb: vi.fn() },
  showModal: vi.fn(),
  ConfirmModal: ({
    strTitle,
    strDescription,
    strOKButtonText,
    onOK,
  }: import("@decky/ui").ConfirmModalProps) => (
    <div role="dialog" aria-label={String(strTitle)}>
      {strDescription}
      <button onClick={onOK}>{strOKButtonText}</button>
    </div>
  ),
  PanelSectionRow: ({ children }: { children: React.ReactNode }) => (
    <div>{children}</div>
  ),
  DialogButton: ({
    children,
    onClick,
    onGamepadFocus: _onGamepadFocus,
    onGamepadBlur: _onGamepadBlur,
    ...props
  }: React.ButtonHTMLAttributes<HTMLButtonElement> & {
    onGamepadFocus?: () => void;
    onGamepadBlur?: () => void;
  }) => (
    <button onClick={onClick} {...props}>
      {children}
    </button>
  ),
  ButtonItem: ({
    children,
    onClick,
    disabled,
    bottomSeparator,
  }: React.ButtonHTMLAttributes<HTMLButtonElement> &
    Pick<import("@decky/ui").ButtonItemProps, "bottomSeparator">) => (
    <button
      onClick={onClick}
      disabled={disabled}
      data-bottom-separator={bottomSeparator ?? "default"}
    >
      {children}
    </button>
  ),
}));
vi.mock("../../src/components/MakoInstallCountdown", () => ({
  MakoInstallCompletion: () => <span>Install complete</span>,
}));
vi.mock("../../src/components/MakoUi", () => ({
  MakoCompactSpinner: () => <span>Working</span>,
}));
vi.mock("../../src/i18n/i18n", () => ({
  default: (_key: string, fallback: string) => fallback,
}));

import { ContentNotices } from "../../src/components/ContentNotices";
import { Navigation, showModal } from "@decky/ui";
import type { LocalDevelopmentBuildInfo } from "../../src/config/devBuildInfo";

afterEach(cleanup);

const developmentBuildInfo: LocalDevelopmentBuildInfo = {
  generatedAt: "2026-08-21T10:00:00.000Z",
  plugin: {
    commit: "abc1234",
    dirty: true,
    frontendDeployed: true,
    backendDeployed: false,
  },
  engine: {
    commit: "def5678",
    dirty: false,
    layer64Sha256: "a".repeat(64),
    layer32Sha256: null,
    flatpakArchiveSha256: "b".repeat(64),
  },
};

const baseProps = {
  developmentBuildInfo: null,
  mainRunningApp: undefined,
  engineUpdateRequired: false,
  installedEngineVersion: undefined,
  expectedEngineVersion: undefined,
  isInstalling: false,
  isInstallCompletionVisible: false,
  isUninstalling: false,
  installationVerified: true,
  onInstall: vi.fn(async () => undefined),
};

describe("content status notices", () => {
  beforeEach(() => {
    window.SP_REACT = React;
  });

  test("retains development identity and reveals deployment details on demand", () => {
    render(
      <ContentNotices
        {...baseProps}
        developmentBuildInfo={developmentBuildInfo}
      />,
    );

    expect(screen.getByText("🧪 Local development deployment")).toBeTruthy();
    expect(screen.getByText("Details").getAttribute("aria-expanded")).toBe(
      "false",
    );
    expect(screen.queryByText(/^64-bit layer:/)).toBeNull();

    fireEvent.click(screen.getByText("Details"));

    expect(screen.getByText("Hide").getAttribute("aria-expanded")).toBe("true");
    expect(screen.getByText("MAKO Decky")).toBeTruthy();
    expect(screen.getByText("MAKO Renderer")).toBeTruthy();
    expect(screen.getByText(/^64-bit layer:/)).toBeTruthy();
    expect(screen.getByText(/^32-bit layer:/)).toBeTruthy();
    expect(
      screen.getByText(/23\.08, 24\.08, 25\.08, 26\.08 deployed/),
    ).toBeTruthy();
  });

  test("renders running and update notices with the existing install action", () => {
    const onInstall = vi.fn(async () => undefined);
    const { rerender } = render(
      <ContentNotices
        {...baseProps}
        mainRunningApp={{ appid: 123, display_name: "Test Game" } as never}
        engineUpdateRequired={true}
        installedEngineVersion="2.0.0"
        expectedEngineVersion="2.1.0"
        onInstall={onInstall}
      />,
    );

    expect(screen.getByText("Test Game")).toBeTruthy();
    expect(screen.getByText("MAKO Renderer update required")).toBeTruthy();
    expect(screen.getByText(/This plugin expects:\s*2\.1\.0/)).toBeTruthy();
    expect(screen.queryByText(/differ from this plugin's copies/)).toBeNull();
    const updateButton = screen.getByRole("button", {
      name: "Update MAKO Renderer",
    });
    expect(updateButton.getAttribute("data-bottom-separator")).toBe("none");
    fireEvent.click(updateButton);
    expect(onInstall).toHaveBeenCalledOnce();

    rerender(
      <ContentNotices
        {...baseProps}
        engineUpdateRequired={true}
        installationVerified={false}
        onInstall={onInstall}
      />,
    );
    expect(
      (
        screen
          .getByText("Update MAKO Renderer")
          .closest("button") as HTMLButtonElement
      ).disabled,
    ).toBe(true);

    rerender(
      <ContentNotices
        {...baseProps}
        engineUpdateRequired={true}
        isInstalling={true}
        onInstall={onInstall}
      />,
    );
    expect(
      (
        screen
          .getByText("Updating MAKO Renderer...")
          .closest("button") as HTMLButtonElement
      ).disabled,
    ).toBe(true);
  });

  test("explains differing installed files when both versions match", () => {
    render(
      <ContentNotices
        {...baseProps}
        engineUpdateRequired={true}
        installedEngineVersion="2.1.0"
        expectedEngineVersion="2.1.0"
      />,
    );

    expect(screen.getByText(/differ from this plugin's copies/)).toBeTruthy();
    expect(screen.queryByText(/This plugin expects:/)).toBeNull();
    expect(screen.queryByText(/then update runtime extensions/)).toBeNull();
    expect(screen.getByText("Update MAKO Renderer")).toBeTruthy();
  });

  test("opens the support dialog before offering Ko-fi by link or QR code", () => {
    render(<ContentNotices {...baseProps} />);
    expect(screen.queryByRole("figure")).toBeNull();
    fireEvent.click(screen.getByRole("button", { name: "Support MAKO" }));
    expect(Navigation.NavigateToExternalWeb).not.toHaveBeenCalled();

    render(<>{vi.mocked(showModal).mock.calls[0][0]}</>);
    const dialog = screen.getByRole("dialog", { name: "Support MAKO" });
    expect(dialog.textContent).toContain(
      "Your support funds development, bug fixes, GPU compute for training and evaluating models, and testing on real hardware.",
    );
    const qr = screen.getByRole("figure");
    expect(qr.textContent).toContain("Scan to open Ko-fi on your device.");
    expect(qr.querySelector("img")?.src).toMatch(/^data:image\/png;base64,/);
    fireEvent.click(
      screen.getByRole("button", { name: "Or open Ko-fi manually" }),
    );
    expect(Navigation.NavigateToExternalWeb).toHaveBeenCalledWith(
      "https://ko-fi.com/eugeniosegala",
    );
  });

  test("places support between development identity and the running game", () => {
    render(
      <ContentNotices
        {...baseProps}
        developmentBuildInfo={developmentBuildInfo}
        mainRunningApp={{ appid: 123, display_name: "Test Game" } as never}
      />,
    );

    const development = screen.getByText("🧪 Local development deployment");
    const support = screen.getByRole("button", { name: "Support MAKO" });
    const running = screen.getByText("Test Game").parentElement;

    expect(
      development.compareDocumentPosition(support) &
        Node.DOCUMENT_POSITION_FOLLOWING,
    ).not.toBe(0);
    expect(
      support.compareDocumentPosition(running!) &
        Node.DOCUMENT_POSITION_FOLLOWING,
    ).not.toBe(0);
    expect(
      support.closest<HTMLElement>(".Mako_BrandButton")?.style.marginTop,
    ).toBe("8px");
    expect(running?.style.marginTop).toBe("8px");
  });
});
