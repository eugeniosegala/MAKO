import { act, cleanup, renderHook } from "@testing-library/react";
import { afterEach, expect, test, vi } from "vitest";
import {
  usePartitionedOutputLimit,
  usePartitionedRefresh,
} from "../../src/hooks/usePartitionedRefresh";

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

function steamLimitStore() {
  const settings = {
    gamescope_enable_app_target_framerate: true,
    gamescope_disable_framelimit: false,
    gamescope_app_target_framerate: 90,
    gamescope_display_refresh_rate: 120,
  };
  const unregister = vi.fn();
  const register = vi.fn((_changed: () => void) => ({ unregister }));
  vi.stubGlobal("settingsStore", { clientSettings: settings });
  vi.stubGlobal("SteamClient", {
    Settings: { RegisterForSettingsArrayChanges: register },
  });
  const state = {
    is_service_available: true,
    is_app_refresh_rate_supported: true,
  };
  const reply = {
    BSuccess: () => true,
    Body: () => ({ toObject: () => ({ state }) }),
  };
  const GetState = vi.fn().mockResolvedValue(reply);
  const service = {
    GetStateHandler: { name: "Gamescope.GetState#1" },
    GetState,
  };
  findModuleExport.mockImplementation((matches) =>
    [{ GetState: vi.fn() }, service].find(matches),
  );
  const changed = () => register.mock.calls[0][0]();
  return { settings, changed, register, unregister, GetState, state, reply };
}

test("reads Steam's selected FPS before launch and follows changes while the game measurement is frozen", async () => {
  const steam = steamLimitStore();
  const { result, rerender, unmount } = renderHook(
    (fps: number | null) => usePartitionedOutputLimit(fps, true),
    { initialProps: null as number | null },
  );
  await act(async () => {});
  expect(result.current).toBe(90);
  rerender(90);
  await act(async () => {
    steam.changed();
    steam.settings.gamescope_app_target_framerate = 45;
  });
  expect(result.current).toBe(45);
  steam.settings.gamescope_disable_framelimit = true;
  await act(async () => steam.changed());
  expect(result.current).toBe(0);
  steam.settings.gamescope_disable_framelimit = false;
  for (const fps of [0, -5, 45.1, NaN, 90000]) {
    steam.settings.gamescope_app_target_framerate = fps;
    await act(async () => steam.changed());
    expect(result.current).toBe(90);
  }
  steam.settings.gamescope_enable_app_target_framerate = false;
  steam.settings.gamescope_app_target_framerate = 30;
  await act(async () => steam.changed());
  expect(result.current).toBe(90);
  expect(steam.GetState).toHaveBeenCalledOnce();
  unmount();
  expect(steam.unregister).toHaveBeenCalledOnce();
});

test("desktop settings, missing services and rejected queries leave the Renderer limit intact", async () => {
  const steam = steamLimitStore();
  const check = async () => {
    const view = renderHook(() => usePartitionedOutputLimit(60, true));
    await act(async () => {});
    expect(view.result.current).toBe(60);
    view.unmount();
  };
  steam.state.is_service_available = false;
  await check();
  steam.state.is_service_available = true;
  steam.state.is_app_refresh_rate_supported = false;
  await check();
  steam.GetState.mockRejectedValueOnce(new Error("No Gamescope"));
  await check();
  findModuleExport.mockReturnValueOnce(undefined);
  await check();
  expect(steam.register).not.toHaveBeenCalled();
});

test("hidden controls skip the Steam limit lookup and ignore a late Gamescope reply", async () => {
  const steam = steamLimitStore();
  let finish!: (value: typeof steam.reply) => void;
  steam.GetState.mockReturnValueOnce(
    new Promise((resolve) => {
      finish = resolve;
    }),
  );
  const { result, rerender } = renderHook(
    (enabled: boolean) => usePartitionedOutputLimit(null, enabled),
    { initialProps: false },
  );
  expect(findModuleExport).not.toHaveBeenCalled();
  rerender(true);
  rerender(false);
  await act(async () => finish(steam.reply));
  expect(result.current).toBeNull();
  expect(steam.register).not.toHaveBeenCalled();
});
