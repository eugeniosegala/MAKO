import React from "react";
import {
  cleanup,
  fireEvent,
  render,
  screen,
  waitFor,
} from "@testing-library/react";
import { afterEach, beforeEach, describe, expect, test, vi } from "vitest";

const mocks = vi.hoisted(() => ({
  checkFgmodDirectory: vi.fn(),
  getLaunchOption: vi.fn(),
  showClipboardErrorToast: vi.fn(),
  showModal: vi.fn(),
}));

const execCommand = vi.fn<typeof document.execCommand>();
const readText = vi.fn<() => Promise<string>>();
const writeText = vi.fn<(text: string) => Promise<void>>();
const deviceCommand = "'/var/home/test user/.local/bin/mako-run' %command%";

vi.mock("@decky/ui", () => ({
  PanelSectionRow: ({ children }: { children: React.ReactNode }) => (
    <div>{children}</div>
  ),
  ButtonItem: ({
    children,
    onClick,
    disabled,
  }: React.ButtonHTMLAttributes<HTMLButtonElement>) => (
    <button onClick={onClick} disabled={disabled}>
      {children}
    </button>
  ),
  showModal: mocks.showModal,
}));
vi.mock("../../src/api/makoApi", () => ({
  checkFgmodDirectory: mocks.checkFgmodDirectory,
  DEFAULT_STEAM_LAUNCH_OPTION: "/home/deck/.local/bin/mako-run %command%",
  getLaunchOption: mocks.getLaunchOption,
}));
vi.mock("../../src/utils/toastUtils", () => ({
  showClipboardErrorToast: mocks.showClipboardErrorToast,
}));
vi.mock("../../src/i18n/i18n", () => ({
  default: (_key: string, fallback: string) => fallback,
}));

vi.mock("../../src/components/LaunchOptionGamesModal", () => ({
  LaunchOptionGamesModal: () => null,
}));

import { FgmodClipboardButton } from "../../src/components/FgmodClipboardButton";
import { LaunchOptionGamesModal } from "../../src/components/LaunchOptionGamesModal";
import { SmartClipboardButton } from "../../src/components/SmartClipboardButton";
import { UsageInstructions } from "../../src/components/UsageInstructions";

describe("clipboard buttons", () => {
  afterEach(() => {
    cleanup();
    delete (globalThis as Record<string, unknown>).SteamClient;
    Reflect.deleteProperty(document, "execCommand");
    Reflect.deleteProperty(navigator, "clipboard");
  });

  beforeEach(() => {
    vi.clearAllMocks();
    window.SP_REACT = React;
    let clipboard = "previous text";
    execCommand.mockReturnValue(false);
    readText.mockImplementation(async () => clipboard);
    writeText.mockImplementation(async (text) => {
      clipboard = text;
    });
    Object.defineProperty(document, "execCommand", {
      configurable: true,
      value: execCommand,
    });
    Object.defineProperty(navigator, "clipboard", {
      configurable: true,
      value: { readText, writeText },
    });
  });

  test("keeps the normal launch-option fallback when its RPC is unavailable", async () => {
    mocks.getLaunchOption.mockRejectedValue(new Error("RPC unavailable"));

    render(<SmartClipboardButton />);
    fireEvent.click(screen.getByText("Copy Launch Option"));

    await screen.findByText("Copied to clipboard");
    expect(writeText).toHaveBeenCalledWith(
      "/home/deck/.local/bin/mako-run %command%",
    );
    expect(mocks.showClipboardErrorToast).not.toHaveBeenCalled();
  });

  test("copies the full selection and restores focus without a second write", async () => {
    mocks.getLaunchOption.mockResolvedValue({ launch_option: deviceCommand });
    let selection = "";
    execCommand.mockImplementation(() => {
      const input = document.activeElement as HTMLTextAreaElement;
      selection = input.value.slice(input.selectionStart, input.selectionEnd);
      return true;
    });
    readText.mockImplementation(async () => selection);
    render(
      <>
        <button>Other action</button>
        <SmartClipboardButton />
      </>,
    );
    const previousFocus = screen.getByRole("button", { name: "Other action" });
    previousFocus.focus();

    fireEvent.click(screen.getByText("Copy Launch Option"));
    await screen.findByText("Copied to clipboard");
    expect(execCommand).toHaveBeenCalledExactlyOnceWith("copy");
    expect(selection).toBe(deviceCommand);
    expect(writeText).not.toHaveBeenCalled();
    expect(document.activeElement).toBe(previousFocus);
    expect(screen.queryByRole("textbox")).toBeNull();
  });

  test("reports a stale clipboard and retries the full device-specific command", async () => {
    mocks.getLaunchOption.mockResolvedValue({ launch_option: deviceCommand });
    execCommand.mockReturnValue(true);
    // Both writes initially claim success while the clipboard still holds old text.
    writeText.mockResolvedValueOnce(undefined);
    render(<SmartClipboardButton />);

    fireEvent.click(screen.getByText("Copy Launch Option"));
    await waitFor(() =>
      expect(mocks.showClipboardErrorToast).toHaveBeenCalledOnce(),
    );
    expect(screen.queryByText("Copied to clipboard")).toBeNull();
    expect(writeText).toHaveBeenCalledExactlyOnceWith(deviceCommand);

    fireEvent.click(screen.getByText("Copy Launch Option"));
    await screen.findByText("Copied to clipboard");
    expect(await readText()).toBe(deviceCommand);
  });

  test("accepts a successful write when Steam blocks clipboard reads", async () => {
    execCommand.mockImplementation(() => {
      throw new Error("Copy unavailable");
    });
    readText.mockRejectedValueOnce(new Error("Read permission denied"));
    mocks.getLaunchOption.mockResolvedValue({ launch_option: deviceCommand });
    render(<SmartClipboardButton />);

    fireEvent.click(screen.getByText("Copy Launch Option"));
    await screen.findByText("Copied to clipboard");
    expect(writeText).toHaveBeenCalledExactlyOnceWith(deviceCommand);
    expect(mocks.showClipboardErrorToast).not.toHaveBeenCalled();
  });

  test("keeps the copy action inside usage instructions before Renderer installation", async () => {
    mocks.getLaunchOption.mockRejectedValue(new Error("Renderer unavailable"));

    render(<UsageInstructions />);

    expect(await screen.findByText("Usage Instructions")).toBeTruthy();
    expect(screen.getByText("Copy Launch Option")).toBeTruthy();
    expect(
      screen.getByText("/home/deck/.local/bin/mako-run %command%"),
    ).toBeTruthy();
  });

  test("offers the game launch-option dialog only when Steam can edit launch options", async () => {
    mocks.getLaunchOption.mockResolvedValue({
      launch_option: "/home/deck/.local/bin/mako-run %command%",
    });
    const { unmount } = render(<UsageInstructions rendererInstalled />);
    await screen.findByText("Usage Instructions");
    expect(screen.queryByText("Add Launch Option to Games")).toBeNull();
    unmount();

    (globalThis as Record<string, unknown>).SteamClient = {
      Apps: {
        RegisterForAppDetails: vi.fn(),
        SetAppLaunchOptions: vi.fn(),
        SetShortcutLaunchOptions: vi.fn(),
      },
    };
    // Shown before Renderer installation too, so games can still be turned off.
    render(<UsageInstructions />);
    const addButton = await screen.findByText("Add Launch Option to Games");
    const copyButton = screen.getByText("Copy Launch Option");
    expect(
      addButton.compareDocumentPosition(copyButton) &
        Node.DOCUMENT_POSITION_FOLLOWING,
    ).toBeTruthy();
    expect(
      screen.getByText(
        'To enable MAKO, select "Add Launch Option to Games", or copy the command below into the game\'s Steam Properties > Launch Options.',
      ),
    ).toBeTruthy();
    for (const button of [addButton, copyButton])
      expect(button.closest(".Mako_BrandButton--compact")).toBeTruthy();
    fireEvent.click(addButton);

    const dialog = mocks.showModal.mock.calls[0][0] as React.ReactElement<{
      rendererInstalled: boolean;
    }>;
    expect(dialog.type).toBe(LaunchOptionGamesModal);
    expect(dialog.props.rendererInstalled).toBe(false);
  });

  test("keeps the DeckyFG provider failure visible instead of copying a partial command", async () => {
    mocks.checkFgmodDirectory.mockResolvedValue({ exists: true });
    mocks.getLaunchOption.mockRejectedValue(new Error("RPC unavailable"));

    render(<FgmodClipboardButton />);
    const fgmodButton = await screen.findByText("Copy MAKO + DeckyFG");
    expect(fgmodButton.closest(".Mako_BrandButton--compact")).toBeTruthy();
    fireEvent.click(fgmodButton);

    await waitFor(() =>
      expect(mocks.showClipboardErrorToast).toHaveBeenCalledOnce(),
    );
    expect(execCommand).not.toHaveBeenCalled();
    expect(writeText).not.toHaveBeenCalled();
    expect(screen.getByText("Copy MAKO + DeckyFG")).toBeTruthy();
  });
});
