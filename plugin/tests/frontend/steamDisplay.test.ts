import { act, cleanup, renderHook } from "@testing-library/react";
import { afterEach, expect, test, vi } from "vitest";
import { usePartitionedRefresh } from "../../src/hooks/usePartitionedRefresh";

const findModuleExport = vi.hoisted(() => vi.fn());
vi.mock("@decky/ui", () => ({ findModuleExport }));

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
  findModuleExport.mockReset();
});

const display = (hz: unknown) => ({
  is_enabled: true,
  current_mode_id: 4,
  modes: [{ id: 4, refresh_hz: hz }],
  supported_refresh_rates: [60, 90, 120, 144],
});

function installSteam() {
  const unregister = vi.fn();
  const register = vi.fn((_changed: () => void) => ({ unregister }));
  const getState = vi.fn();
  vi.stubGlobal("SystemDisplayManagerStore", { GetState: getState });
  vi.stubGlobal("SteamClient", {
    System: {
      DisplayManager: { RegisterForStateChanges: register, GetState: vi.fn() },
    },
  });
  const change = () => register.mock.calls[register.mock.calls.length - 1][0]();
  return { getState, unregister, register, change };
}

test("tracks the active display across docking and ignores superseded and late replies", async () => {
  const steam = installSteam();
  let finish!: (state: unknown) => void;
  steam.getState.mockReturnValueOnce(
    new Promise((resolve) => {
      finish = resolve;
    }),
  );
  const { result, rerender, unmount } = renderHook(
    (hz: number | null) => usePartitionedRefresh(hz, true),
    { initialProps: null as number | null },
  );
  steam.getState.mockResolvedValueOnce({
    displays: [display(90), { ...display(144), is_primary: true }],
  });
  await act(async () => steam.change());
  expect(result.current).toBe(144);
  await act(async () => finish({ displays: [display(90)] }));
  expect(result.current).toBe(144);
  steam.getState.mockResolvedValueOnce({
    displays: [
      { ...display(144), is_primary: true, is_enabled: false },
      display(60),
    ],
  });
  await act(async () => steam.change());
  expect(result.current).toBe(60);
  rerender(90);
  expect(steam.unregister).toHaveBeenCalledOnce();
  await act(async () => steam.change());
  expect(steam.getState).toHaveBeenCalledTimes(3);
  expect(result.current).toBe(90);
  steam.getState.mockResolvedValueOnce({ displays: [display(72)] });
  await act(async () => rerender(null));
  expect(result.current).toBe(72);
  unmount();
  expect(steam.unregister).toHaveBeenCalledTimes(2);
});

test("does no Steam work for a hidden editor or a known game rate", () => {
  const steam = installSteam();
  const { result } = renderHook(() => usePartitionedRefresh(90, true));
  expect(result.current).toBe(90);
  renderHook(() => usePartitionedRefresh(null, false));
  expect(steam.getState).not.toHaveBeenCalled();
  expect(steam.register).not.toHaveBeenCalled();
});

test("unknown modes and display read failures never turn into a supported maximum", async () => {
  const steam = installSteam();
  steam.getState.mockResolvedValue({ displays: [display(90)] });
  const { result } = renderHook(() => usePartitionedRefresh(0, true));
  await act(async () => {});
  expect(result.current).toBe(90);
  for (const d of [
    display(0),
    display("90"),
    display(90000),
    { ...display(90), current_mode_id: 7 },
    { ...display(90), is_enabled: false },
  ]) {
    steam.getState.mockResolvedValueOnce({ displays: [d] });
    await act(async () => steam.change());
    expect(result.current).toBeNull();
  }
  steam.getState.mockRejectedValueOnce(new Error("Steam unavailable"));
  await act(async () => steam.change());
  expect(result.current).toBeNull();
});

test("can read Steam's lazy display store before display settings opens", async () => {
  const steam = installSteam();
  vi.stubGlobal("SystemDisplayManagerStore", undefined);
  steam.register.mockImplementation(() => {
    throw new Error("events unavailable");
  });
  const store = {
    Get: () => ({ GetState: async () => ({ displays: [display(90)] }) }),
    prototype: { GetState: vi.fn(), ClearModeOverride: vi.fn() },
  };
  findModuleExport.mockImplementation((matches) =>
    [class {}, store].find(matches),
  );
  const { result } = renderHook(() => usePartitionedRefresh(null, true));
  await act(async () => {});
  expect(result.current).toBe(90);
});
