import { act, cleanup, renderHook } from "@testing-library/react";
import { afterEach, expect, test, vi } from "vitest";
import { registerSteamFrameLimit } from "../../src/utils/steamFrameLimit";
import {
  usePartitionedOutputLimit,
  usePartitionedRefresh,
} from "../../src/hooks/usePartitionedRefresh";

const decky = vi.hoisted(() => {
  const findModuleExport = vi.fn();
  return {
    findModuleExport,
    findVar: undefined as typeof findModuleExport | undefined,
    Router: {
      MainRunningApp: undefined as { appid: number | string } | undefined,
    },
  };
});
const { findModuleExport, Router: router } = decky;
const publish = vi.hoisted(() => vi.fn());
vi.mock("@decky/ui", () => decky);
vi.mock("../../src/api/makoApi", () => ({ setSteamFrameLimit: publish }));

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
  vi.useRealTimers();
  router.MainRunningApp = undefined;
  publish.mockReset();
  findModuleExport.mockReset();
  decky.findVar = undefined;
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

test.each(["export", "scope"])("reads the lazy Steam display store from a module %s", async (source) => {
  const steam = installSteam();
  vi.stubGlobal("SystemDisplayManagerStore", undefined);
  steam.register.mockImplementation(() => {
    throw new Error("events unavailable");
  });
  const store = {
    Get: () => ({ GetState: async () => ({ displays: [display(90)] }) }),
    prototype: { GetState: vi.fn(), ClearModeOverride: vi.fn() },
  };
  const lookup = vi.fn((matches) => [class {}, store].find(matches));
  if (source === "scope") decky.findVar = lookup;
  else findModuleExport.mockImplementation(lookup);
  const { result } = renderHook(() => usePartitionedRefresh(null, true));
  await act(async () => {});
  expect(result.current).toBe(90);
  expect(lookup).toHaveBeenCalledOnce();
});

function steamLimitStore(lookup = findModuleExport) {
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
  lookup.mockImplementation((matches) =>
    [{ GetState: vi.fn() }, service].find(matches),
  );
  const changed = () => register.mock.calls[0][0]();
  return { settings, changed, register, unregister, GetState, state, reply };
}

test("Decky 4 finds a scoped Gamescope service and follows the live Steam limit", async () => {
  decky.findVar = vi.fn();
  const steam = steamLimitStore(decky.findVar);
  const panel = renderHook(() => usePartitionedOutputLimit(60, true));
  await act(async () => {});
  expect(panel.result.current).toBe(90);
  steam.settings.gamescope_disable_framelimit = true;
  await act(async () => steam.changed());
  expect(panel.result.current).toBe(0);
  expect(decky.findVar).toHaveBeenCalledOnce();
  panel.unmount();
  expect(steam.unregister).toHaveBeenCalledOnce();
});

test("a matching Gamescope export skips the module scope search", async () => {
  decky.findVar = vi.fn();
  steamLimitStore();
  const panel = renderHook(() => usePartitionedOutputLimit(null, true));
  await act(async () => {});
  expect(panel.result.current).toBe(90);
  expect(decky.findVar).not.toHaveBeenCalled();
});

test("relays only a running game's limit while the panel is closed and releases it on exit", async () => {
  vi.useFakeTimers();
  const steam = steamLimitStore();
  const stop = registerSteamFrameLimit();
  await vi.advanceTimersByTimeAsync(5000);
  expect(steam.GetState).not.toHaveBeenCalled();
  expect(publish).not.toHaveBeenCalled();

  router.MainRunningApp = { appid: "3240220" };
  steam.settings.gamescope_app_target_framerate = 60;
  await vi.advanceTimersByTimeAsync(5000);
  expect(publish).toHaveBeenLastCalledWith(3240220, 60);
  steam.changed();
  await vi.advanceTimersByTimeAsync(0);
  expect(publish).toHaveBeenCalledOnce();
  steam.settings.gamescope_disable_framelimit = true;
  steam.changed();
  await vi.advanceTimersByTimeAsync(0);
  expect(publish).toHaveBeenLastCalledWith(3240220, 0);

  // The heartbeat recovers from both a lost change event and an RPC failure.
  publish.mockRejectedValueOnce(new Error("backend reloading"));
  steam.settings.gamescope_disable_framelimit = false;
  steam.settings.gamescope_app_target_framerate = 90;
  await vi.advanceTimersByTimeAsync(10000);
  expect(publish.mock.calls.slice(-2)).toEqual([[3240220, 90], [3240220, 90]]);
  router.MainRunningApp = { appid: 730 };
  await vi.advanceTimersByTimeAsync(5000);
  expect(publish.mock.calls.slice(-2)).toEqual([[3240220, null], [730, 90]]);
  expect(steam.unregister).toHaveBeenCalledOnce();
  router.MainRunningApp = undefined;
  await vi.advanceTimersByTimeAsync(5000);
  expect(publish).toHaveBeenLastCalledWith(730, null);
  stop();
  expect(vi.getTimerCount()).toBe(0);
});

test("the running game recovers from late Steam settings and a failed Gamescope query", async () => {
  vi.useFakeTimers();
  const steam = steamLimitStore();
  router.MainRunningApp = { appid: 3240220 };
  vi.stubGlobal("settingsStore", undefined);
  const stop = registerSteamFrameLimit();
  try {
    await vi.advanceTimersByTimeAsync(0);
    expect(publish).not.toHaveBeenCalled();
    steam.settings.gamescope_app_target_framerate = 60;
    vi.stubGlobal("settingsStore", { clientSettings: steam.settings });
    steam.GetState.mockRejectedValueOnce(new Error("starting up"));
    await vi.advanceTimersByTimeAsync(5000);
    expect(steam.GetState).toHaveBeenCalledOnce();
    expect(publish).not.toHaveBeenCalled();
    await vi.advanceTimersByTimeAsync(10000);
    expect(publish).toHaveBeenLastCalledWith(3240220, 60);
    expect(steam.register).toHaveBeenCalledOnce();
    expect(steam.GetState).toHaveBeenCalledTimes(2);
  } finally {
    stop();
  }
  expect(vi.getTimerCount()).toBe(0);
});

test("an open panel follows the relay after a missed Steam notification", async () => {
  vi.useFakeTimers();
  const steam = steamLimitStore();
  router.MainRunningApp = { appid: 730 };
  const stop = registerSteamFrameLimit();
  const panel = renderHook(() => usePartitionedOutputLimit(null, true));
  try {
    await act(async () => vi.advanceTimersByTimeAsync(0));
    expect(panel.result.current).toBe(90);
    steam.settings.gamescope_app_target_framerate = 60;
    await act(async () => vi.advanceTimersByTimeAsync(5000));
    expect(publish).toHaveBeenLastCalledWith(730, 60);
    expect(panel.result.current).toBe(60);
    panel.unmount();
    expect(steam.unregister).not.toHaveBeenCalled();
    expect(steam.GetState).toHaveBeenCalledOnce();
    expect(steam.register).toHaveBeenCalledOnce();
  } finally {
    stop();
  }
  expect(steam.unregister).toHaveBeenCalledOnce();
});

test("startup retries are bounded and late replies cannot replace a new game's reading", async () => {
  vi.useFakeTimers();
  const steam = steamLimitStore();
  router.MainRunningApp = { appid: 730 };
  let finish!: (value: typeof steam.reply) => void;
  steam.GetState.mockReturnValueOnce(
    new Promise((resolve) => { finish = resolve; }),
  ).mockRejectedValue(new Error("unavailable"));
  const stop = registerSteamFrameLimit();
  try {
    await vi.advanceTimersByTimeAsync(60000);
    expect(steam.GetState).toHaveBeenCalledTimes(3);
    expect(publish).not.toHaveBeenCalled();
    steam.GetState.mockResolvedValue(steam.reply);
    router.MainRunningApp = { appid: 3240220 };
    await vi.advanceTimersByTimeAsync(5000);
    finish(steam.reply);
    await vi.advanceTimersByTimeAsync(0);
    expect(steam.register).toHaveBeenCalledOnce();
    expect(publish.mock.calls).toEqual([[3240220, 90]]);
  } finally {
    stop();
  }
});

test("unloading releases a published limit and unsupported Gamescope never publishes", async () => {
  vi.useFakeTimers();
  const steam = steamLimitStore();
  router.MainRunningApp = { appid: 730 };
  steam.state.is_service_available = false;
  const stopDesktop = registerSteamFrameLimit();
  await vi.advanceTimersByTimeAsync(10000);
  expect(steam.GetState).toHaveBeenCalledOnce();
  expect(publish).not.toHaveBeenCalled();
  stopDesktop();
  steam.state.is_service_available = true;
  const stop = registerSteamFrameLimit();
  await vi.advanceTimersByTimeAsync(0);
  stop();
  await vi.advanceTimersByTimeAsync(10000);
  expect(publish.mock.calls).toEqual([[730, 90], [730, null]]);
  expect(steam.unregister).toHaveBeenCalledOnce();
});

test("a delayed update sends only the newest slider reading next", async () => {
  vi.useFakeTimers();
  const steam = steamLimitStore();
  router.MainRunningApp = { appid: 730 };
  let finish!: () => void;
  publish.mockReturnValueOnce(new Promise<void>((resolve) => { finish = resolve; }));
  const stop = registerSteamFrameLimit();
  await vi.advanceTimersByTimeAsync(0);
  for (const fps of [80, 75, 60]) {
    steam.settings.gamescope_app_target_framerate = fps;
    steam.changed();
    await vi.advanceTimersByTimeAsync(0);
  }
  expect(publish).toHaveBeenCalledOnce();
  finish();
  await vi.advanceTimersByTimeAsync(0);
  expect(publish.mock.calls).toEqual([[730, 90], [730, 60]]);
  stop();
});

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

test("an open preview recovers a late Gamescope service without publishing before launch", async () => {
  vi.useFakeTimers();
  decky.findVar = vi.fn();
  const steam = steamLimitStore(decky.findVar);
  decky.findVar.mockReturnValueOnce(undefined);
  const stop = registerSteamFrameLimit();
  const panel = renderHook(() => usePartitionedOutputLimit(60, true));
  try {
    await act(async () => vi.advanceTimersByTimeAsync(0));
    expect(panel.result.current).toBe(60);
    await act(async () => vi.advanceTimersByTimeAsync(5000));
    expect(panel.result.current).toBe(90);
    expect(steam.register).toHaveBeenCalledOnce();
    expect(publish).not.toHaveBeenCalled();
    panel.unmount();
    await vi.advanceTimersByTimeAsync(10000);
    expect(decky.findVar).toHaveBeenCalledTimes(2);
    expect(steam.unregister).toHaveBeenCalledOnce();
  } finally {
    stop();
  }
});

test("a late display store updates the open preview without waiting for a mode change", async () => {
  vi.useFakeTimers();
  const steam = installSteam();
  vi.stubGlobal("SystemDisplayManagerStore", undefined);
  const panel = renderHook(() => usePartitionedRefresh(null, true));
  await act(async () => vi.advanceTimersByTimeAsync(0));
  expect(panel.result.current).toBeNull();
  steam.getState.mockResolvedValue({ displays: [display(144)] });
  vi.stubGlobal("SystemDisplayManagerStore", { GetState: steam.getState });
  await act(async () => vi.advanceTimersByTimeAsync(5000));
  expect(panel.result.current).toBe(144);
  expect(steam.getState).toHaveBeenCalledOnce();
  expect(steam.register).toHaveBeenCalledOnce();
  expect(vi.getTimerCount()).toBe(0);
  panel.unmount();
  expect(steam.unregister).toHaveBeenCalledOnce();
});

test("display discovery stops after bounded retries or as soon as Renderer takes over", async () => {
  vi.useFakeTimers();
  const steam = installSteam();
  vi.stubGlobal("SystemDisplayManagerStore", undefined);
  const panel = renderHook((hz: number | null) => usePartitionedRefresh(hz, true), {
    initialProps: null as number | null,
  });
  await act(async () => vi.advanceTimersByTimeAsync(60000));
  expect(findModuleExport).toHaveBeenCalledTimes(3);
  expect(vi.getTimerCount()).toBe(0);
  panel.rerender(90);
  panel.rerender(null);
  await act(async () => vi.advanceTimersByTimeAsync(0));
  panel.rerender(120);
  expect(vi.getTimerCount()).toBe(0);
  expect(steam.unregister).toHaveBeenCalledTimes(2);
  expect(panel.result.current).toBe(120);
});
