import React from "react";
import { act, cleanup, render, renderHook, screen } from "@testing-library/react";
import { afterEach, beforeEach, describe, expect, test, vi } from "vitest";
import type { MakoFgShaderStatusResult } from "../../src/api/makoApi";

const { getMakoFgShaderStatus, prepareMakoFgShaders } = vi.hoisted(() => ({
  getMakoFgShaderStatus: vi.fn(),
  prepareMakoFgShaders: vi.fn(),
}));

vi.mock("../../src/api/makoApi", () => ({ getMakoFgShaderStatus, prepareMakoFgShaders }));
vi.mock("@decky/ui", () => ({
  PanelSectionRow: ({ children }: { children: React.ReactNode }) => (
    <div>{children}</div>
  ),
  ButtonItem: ({ children, onClick }: { children: React.ReactNode; onClick: () => void }) => (
    <button onClick={onClick}>{children}</button>
  ),
}));
vi.mock("../../src/i18n/i18n", () => ({
  default: (
    _key: string,
    fallback: string,
    values: Record<string, string | number> = {},
  ) =>
    Object.entries(values).reduce(
      (text, [name, value]) => text.split(`{${name}}`).join(String(value)),
      fallback,
    ),
}));

import {
  StatusDisplay,
  canPrepareMakoFgShaders,
  makoFgShaderRow,
} from "../../src/components/StatusDisplay";
import { useMakoFgShaderStatus } from "../../src/hooks/useMakoFgShaderStatus";

function status(
  state: MakoFgShaderStatusResult["state"],
  completed = 0,
  total = 0,
  error: string | null = null,
): MakoFgShaderStatusResult {
  return {
    success: true,
    state,
    completed_steps: completed,
    total_steps: total,
    seconds: null,
    finished_at: null,
    error,
  };
}

const settle = () => act(() => vi.advanceTimersByTimeAsync(0));

describe("MAKO FG shader status", () => {
  beforeEach(() => {
    vi.useFakeTimers();
    getMakoFgShaderStatus.mockReset();
    prepareMakoFgShaders.mockReset();
    window.SP_REACT = React;
  });
  afterEach(() => {
    cleanup();
    vi.useRealTimers();
  });

  test("describes each preparation state and hides without MAKO FG", () => {
    expect(makoFgShaderRow(status("ready"))).toEqual({
      state: "ready",
      text: "MAKO FG shaders ready",
    });
    expect(makoFgShaderRow(status("preparing", 1, 2))).toEqual({
      state: "checking",
      text: "Preparing MAKO FG shaders (1 of 2)",
    });
    expect(makoFgShaderRow(status("not-prepared"))).toEqual({
      state: "checking",
      text: "MAKO FG shaders compile at the next game launch",
    });
    expect(makoFgShaderRow(status("failed"))).toEqual({
      state: "missing",
      text: "MAKO FG shaders could not be prepared",
    });
    expect(makoFgShaderRow(status("unavailable"))).toBeNull();
    expect(makoFgShaderRow(null)).toBeNull();
  });

  test("a failure shows its reason, shortened, and offers another preparation", () => {
    expect(makoFgShaderRow(status("failed", 2, 2, "AMD GPU (FP16): device lost"))).toEqual({
      state: "missing",
      text: "MAKO FG shaders could not be prepared",
      detail: "AMD GPU (FP16): device lost",
    });
    const long = makoFgShaderRow(status("failed", 2, 2, "x".repeat(400)));
    expect(long?.detail?.length).toBe(160);
    expect(long?.detail?.endsWith("…")).toBe(true);
    expect(canPrepareMakoFgShaders(status("failed"), false)).toBe(true);
    expect(canPrepareMakoFgShaders(status("not-prepared"), false)).toBe(true);
    for (const state of ["ready", "preparing", "unavailable"] as const)
      expect(canPrepareMakoFgShaders(status(state), false)).toBe(false);
    // A requested preparation shows as starting until the backend reports it.
    expect(canPrepareMakoFgShaders(status("failed"), true)).toBe(false);
    // An older installed Renderer may lack the command; its update prepares instead.
    expect(canPrepareMakoFgShaders(status("failed"), false, true)).toBe(false);
    expect(canPrepareMakoFgShaders(status("not-prepared"), false, true)).toBe(false);
    expect(makoFgShaderRow(status("failed"), true)?.text).toBe("Preparing MAKO FG shaders…");
    expect(makoFgShaderRow(status("unavailable"), true)).toBeNull();
  });

  test("polls quickly while preparing and slowly once ready", async () => {
    getMakoFgShaderStatus
      .mockResolvedValueOnce(status("preparing", 0, 2))
      .mockResolvedValueOnce(status("preparing", 1, 2))
      .mockResolvedValue(status("ready", 2, 2));
    const { result } = renderHook(() => useMakoFgShaderStatus(true));
    await settle();
    expect(result.current.status?.completed_steps).toBe(0);
    await act(() => vi.advanceTimersByTimeAsync(2000));
    expect(result.current.status?.completed_steps).toBe(1);
    await act(() => vi.advanceTimersByTimeAsync(2000));
    expect(result.current.status?.state).toBe("ready");
    await act(() => vi.advanceTimersByTimeAsync(14000));
    expect(getMakoFgShaderStatus).toHaveBeenCalledTimes(3);
    await act(() => vi.advanceTimersByTimeAsync(1000));
    expect(getMakoFgShaderStatus).toHaveBeenCalledTimes(4);
  });

  test("an older backend without the status shows no row", async () => {
    getMakoFgShaderStatus.mockRejectedValue(new Error("unknown method"));
    render(<StatusDisplay dllDetected={false} isInstalled={true} installationStatus="" />);
    await settle();
    expect(screen.queryByText(/MAKO FG shaders/)).toBeNull();
  });

  test("the button starts a preparation and the card follows it", async () => {
    getMakoFgShaderStatus.mockResolvedValue(status("failed", 2, 2, "device lost"));
    prepareMakoFgShaders.mockResolvedValue({ success: true, error: null });
    render(<StatusDisplay dllDetected={true} isInstalled={true} installationStatus="" />);
    await settle();
    expect(screen.getByText("device lost")).toBeTruthy();
    getMakoFgShaderStatus.mockResolvedValue(status("failed", 2, 2, "device lost"));
    await act(async () => screen.getByText("Prepare MAKO FG shaders").click());
    await settle();
    expect(prepareMakoFgShaders).toHaveBeenCalledTimes(1);
    expect(screen.getByText("Preparing MAKO FG shaders…")).toBeTruthy();
    expect(screen.queryByText("Prepare MAKO FG shaders")).toBeNull();
    getMakoFgShaderStatus.mockResolvedValue(status("preparing", 1, 2));
    await act(() => vi.advanceTimersByTimeAsync(2000));
    expect(screen.getByText("Preparing MAKO FG shaders (1 of 2)")).toBeTruthy();
    getMakoFgShaderStatus.mockResolvedValue(status("ready", 2, 2));
    await act(() => vi.advanceTimersByTimeAsync(2000));
    expect(screen.getByText("MAKO FG shaders ready")).toBeTruthy();
  });

  test("a preparation that cannot start leaves the button in place", async () => {
    getMakoFgShaderStatus.mockResolvedValue(status("not-prepared"));
    prepareMakoFgShaders.mockResolvedValue({ success: false, error: "MAKO Renderer is not installed" });
    render(<StatusDisplay dllDetected={true} isInstalled={true} installationStatus="" />);
    await settle();
    await act(async () => screen.getByText("Prepare MAKO FG shaders").click());
    await settle();
    expect(screen.getByText("Prepare MAKO FG shaders")).toBeTruthy();
    expect(screen.getByText("MAKO FG shaders compile at the next game launch")).toBeTruthy();
  });

  test("a pending Renderer update keeps the row but offers only the update", async () => {
    getMakoFgShaderStatus.mockResolvedValue(status("not-prepared"));
    render(
      <StatusDisplay
        dllDetected={true}
        isInstalled={true}
        installationStatus=""
        engineUpdateRequired={true}
      />,
    );
    await settle();
    expect(screen.getByText("MAKO FG shaders compile at the next game launch")).toBeTruthy();
    expect(screen.queryByText("Prepare MAKO FG shaders")).toBeNull();
  });

  test("the status card shows the row for an installed Renderer only", async () => {
    getMakoFgShaderStatus.mockResolvedValue(status("ready", 2, 2));
    const { rerender } = render(
      <StatusDisplay dllDetected={true} isInstalled={false} installationStatus="" />,
    );
    await settle();
    expect(getMakoFgShaderStatus).not.toHaveBeenCalled();
    rerender(<StatusDisplay dllDetected={true} isInstalled={true} installationStatus="" />);
    await settle();
    expect(screen.getByText("MAKO FG shaders ready")).toBeTruthy();
  });

  test("the shader row sits between the Renderer and the optional Lossless Scaling rows", async () => {
    getMakoFgShaderStatus.mockResolvedValue(status("ready", 2, 2));
    render(<StatusDisplay dllDetected={false} isInstalled={true} installationStatus="" />);
    await settle();
    const renderer = screen.getByText("MAKO Renderer installed");
    const shaders = screen.getByText("MAKO FG shaders ready");
    const lossless = screen.getByText("Lossless Scaling not installed (optional)");
    expect(renderer.compareDocumentPosition(shaders) & Node.DOCUMENT_POSITION_FOLLOWING).toBeTruthy();
    expect(shaders.compareDocumentPosition(lossless) & Node.DOCUMENT_POSITION_FOLLOWING).toBeTruthy();
  });
});
