import { act, cleanup, renderHook } from "@testing-library/react";
import { afterEach, beforeEach, describe, expect, test, vi } from "vitest";
import { getDefaults } from "../../src/config/configSchema";
import {
  BASE_FPS_CAP_SAVE_DELAY_MS,
  PROFILE_CONFIG_SAVE_DELAY_MS,
  useProfileConfigWriter,
} from "../../src/hooks/useProfileConfigWriter";

describe("profile configuration writer", () => {
  beforeEach(() => {
    vi.useFakeTimers();
  });

  afterEach(() => {
    cleanup();
    vi.useRealTimers();
  });

  test("flush waits for pending persistence before power profiles can be cloned", async () => {
    let finishWrite!: (value: { success: boolean }) => void;
    const updateProfileConfigFields = vi.fn().mockReturnValue(
      new Promise((resolve) => {
        finishWrite = resolve;
      }),
    );
    const { result } = renderHook(() =>
      useProfileConfigWriter({
        editingProfile: "game",
        getEditingProfile: () => "game",
        updateProfileConfigFields,
        loadProfileConfig: vi.fn(async () => undefined),
        applyConfigPatch: vi.fn(),
        replaceConfig: vi.fn(),
      }),
    );
    act(() => void result.current.saveConfigField("target_fps", 60));
    const finished = vi.fn();
    const flushing = result.current.flushConfigChanges().then(finished);
    expect(updateProfileConfigFields).toHaveBeenCalledWith("game", {
      target_fps: 60,
    });
    expect(finished).not.toHaveBeenCalled();
    await act(async () => {
      finishWrite({ success: true });
      await flushing;
    });
    expect(finished).toHaveBeenCalledOnce();
    await vi.advanceTimersByTimeAsync(PROFILE_CONFIG_SAVE_DELAY_MS);
    expect(updateProfileConfigFields).toHaveBeenCalledOnce();
  });

  test("persists queued edits without replacing a power-mode load in progress", async () => {
    let canEdit = true;
    const updateProfileConfigFields = vi.fn().mockResolvedValue({
      success: true,
      config: { ...getDefaults(), target_fps: 60 },
    });
    const applyConfigPatch = vi.fn();
    const replaceConfig = vi.fn();
    const { result } = renderHook(() =>
      useProfileConfigWriter({
        editingProfile: "game",
        editingPowerMode: "handheld",
        getEditingProfile: () => "game",
        getEditingPowerMode: () => "handheld",
        canEditConfig: () => canEdit,
        updateProfileConfigFields,
        loadProfileConfig: vi.fn(async () => undefined),
        applyConfigPatch,
        replaceConfig,
      }),
    );
    act(() => void result.current.saveConfigField("target_fps", 60));
    canEdit = false;
    act(() => void result.current.saveConfigField("target_fps", 120));
    await act(async () => {
      await vi.advanceTimersByTimeAsync(PROFILE_CONFIG_SAVE_DELAY_MS);
    });
    expect(updateProfileConfigFields).toHaveBeenCalledWith(
      "game",
      { target_fps: 60 },
      "handheld",
    );
    expect(applyConfigPatch).toHaveBeenCalledOnce();
    expect(replaceConfig).not.toHaveBeenCalled();
  });

  test("coalesces a control burst into one latest-value profile patch", async () => {
    const canonicalConfig = {
      ...getDefaults(),
      scaling_enabled: true,
      scaling_sharpness: 0.73,
    };
    const updateProfileConfigFields = vi.fn().mockResolvedValue({
      success: true,
      config: canonicalConfig,
      message: "updated",
      error: null,
    });
    const applyConfigPatch = vi.fn();
    const replaceConfig = vi.fn();
    const loadProfileConfig = vi.fn(async () => undefined);
    const { result } = renderHook(() =>
      useProfileConfigWriter({
        editingProfile: "game",
        getEditingProfile: () => "game",
        updateProfileConfigFields,
        loadProfileConfig,
        applyConfigPatch,
        replaceConfig,
      }),
    );

    act(() => {
      void result.current.saveConfigField("scaling_enabled", true);
      for (let step = 51; step <= 73; step += 1) {
        void result.current.saveConfigField("scaling_sharpness", step / 100);
      }
    });

    expect(applyConfigPatch).toHaveBeenCalledTimes(24);
    expect(updateProfileConfigFields).not.toHaveBeenCalled();

    await act(async () => {
      await vi.advanceTimersByTimeAsync(PROFILE_CONFIG_SAVE_DELAY_MS - 1);
    });
    expect(updateProfileConfigFields).not.toHaveBeenCalled();

    await act(async () => {
      await vi.advanceTimersByTimeAsync(1);
    });

    expect(updateProfileConfigFields).toHaveBeenCalledOnce();
    expect(updateProfileConfigFields).toHaveBeenCalledWith("game", {
      scaling_enabled: true,
      scaling_sharpness: 0.73,
    });
    expect(replaceConfig).toHaveBeenCalledWith(canonicalConfig);
    expect(loadProfileConfig).not.toHaveBeenCalled();
  });

  test("restarts the Game FPS Limit trailing window for edits spaced over time", async () => {
    const updateProfileConfigFields = vi.fn().mockResolvedValue({
      success: true,
      config: {
        ...getDefaults(),
        base_fps_cap: 80,
        dynamic_cadence_recovery: false,
      },
      message: "updated",
      error: null,
    });
    const { result } = renderHook(() =>
      useProfileConfigWriter({
        editingProfile: "game",
        getEditingProfile: () => "game",
        updateProfileConfigFields,
        loadProfileConfig: vi.fn(async () => undefined),
        applyConfigPatch: vi.fn(),
        replaceConfig: vi.fn(),
      }),
    );

    // Each pause exceeds the ordinary 250 ms delay, and the complete drag
    // exceeds one second. Only a full quiet second after the final edit saves.
    for (const baseFpsCap of [1, 9, 10, 53]) {
      act(() => {
        void result.current.saveConfigChanges({
          base_fps_cap: baseFpsCap,
          dynamic_cadence_recovery: false,
        });
      });
      await act(async () => {
        await vi.advanceTimersByTimeAsync(300);
      });
      expect(updateProfileConfigFields).not.toHaveBeenCalled();
    }
    act(() => {
      void result.current.saveConfigChanges({
        base_fps_cap: 80,
        dynamic_cadence_recovery: false,
      });
    });

    await act(async () => {
      await vi.advanceTimersByTimeAsync(BASE_FPS_CAP_SAVE_DELAY_MS - 1);
    });
    expect(updateProfileConfigFields).not.toHaveBeenCalled();

    await act(async () => {
      await vi.advanceTimersByTimeAsync(1);
    });
    expect(updateProfileConfigFields).toHaveBeenCalledOnce();
    expect(updateProfileConfigFields).toHaveBeenCalledWith("game", {
      base_fps_cap: 80,
      dynamic_cadence_recovery: false,
    });
  });

  test("does not clear supersampling when a later factor edit is saved", async () => {
    const supersamplingConfig = {
      ...getDefaults(),
      scaling_supersampling: true,
    };
    const factorConfig = {
      ...supersamplingConfig,
      scaling_factor: 1.6,
    };
    const updateProfileConfigFields = vi
      .fn()
      .mockResolvedValueOnce({
        success: true,
        config: supersamplingConfig,
        message: "updated",
        error: null,
      })
      .mockResolvedValueOnce({
        success: true,
        config: factorConfig,
        message: "updated",
        error: null,
      });
    const replaceConfig = vi.fn();
    const { result } = renderHook(() =>
      useProfileConfigWriter({
        editingProfile: "game",
        getEditingProfile: () => "game",
        updateProfileConfigFields,
        loadProfileConfig: vi.fn(async () => undefined),
        applyConfigPatch: vi.fn(),
        replaceConfig,
      }),
    );

    act(
      () => void result.current.saveConfigField("scaling_supersampling", true),
    );
    await act(async () => {
      await vi.advanceTimersByTimeAsync(PROFILE_CONFIG_SAVE_DELAY_MS);
    });
    expect(updateProfileConfigFields).toHaveBeenNthCalledWith(1, "game", {
      scaling_supersampling: true,
    });

    act(() => void result.current.saveConfigField("scaling_factor", 1.6));
    await act(async () => {
      await vi.advanceTimersByTimeAsync(PROFILE_CONFIG_SAVE_DELAY_MS);
    });

    expect(updateProfileConfigFields).toHaveBeenNthCalledWith(2, "game", {
      scaling_factor: 1.6,
    });
    expect(replaceConfig).toHaveBeenLastCalledWith(factorConfig);
    expect(factorConfig.scaling_supersampling).toBe(true);
  });

  test("allows only one backend write in flight", async () => {
    let resolveFirstWrite: ((value: unknown) => void) | undefined;
    const firstWrite = new Promise((resolve) => {
      resolveFirstWrite = resolve;
    });
    const updateProfileConfigFields = vi
      .fn()
      .mockReturnValueOnce(firstWrite)
      .mockResolvedValue({
        success: true,
        config: { ...getDefaults(), flow_scale: 0.8 },
        message: "updated",
        error: null,
      });
    const { result } = renderHook(() =>
      useProfileConfigWriter({
        editingProfile: "game",
        getEditingProfile: () => "game",
        updateProfileConfigFields,
        loadProfileConfig: vi.fn(async () => undefined),
        applyConfigPatch: vi.fn(),
        replaceConfig: vi.fn(),
      }),
    );

    act(() => void result.current.saveConfigField("flow_scale", 0.7));
    await act(async () => {
      await vi.advanceTimersByTimeAsync(PROFILE_CONFIG_SAVE_DELAY_MS);
    });
    expect(updateProfileConfigFields).toHaveBeenCalledOnce();

    act(() => {
      for (let step = 71; step <= 80; step += 1) {
        void result.current.saveConfigField("flow_scale", step / 100);
      }
    });
    await act(async () => {
      await vi.advanceTimersByTimeAsync(PROFILE_CONFIG_SAVE_DELAY_MS);
    });
    expect(updateProfileConfigFields).toHaveBeenCalledOnce();

    await act(async () => {
      resolveFirstWrite?.({
        success: true,
        config: { ...getDefaults(), flow_scale: 0.7 },
        message: "updated",
        error: null,
      });
      await Promise.resolve();
    });
    await act(async () => {
      await vi.advanceTimersByTimeAsync(PROFILE_CONFIG_SAVE_DELAY_MS);
    });

    expect(updateProfileConfigFields).toHaveBeenCalledTimes(2);
    expect(updateProfileConfigFields).toHaveBeenLastCalledWith("game", {
      flow_scale: 0.8,
    });
  });

  test("keeps a queued writer bound to its original profile", async () => {
    let currentProfile = "first-game";
    const getEditingProfile = () => currentProfile;
    const updateProfileConfigFields = vi.fn().mockResolvedValue({
      success: true,
      config: { ...getDefaults(), target_fps: 90 },
      message: "updated",
      error: null,
    });
    const replaceConfig = vi.fn();
    const { result, rerender } = renderHook(
      ({ editingProfile }) =>
        useProfileConfigWriter({
          editingProfile,
          getEditingProfile,
          updateProfileConfigFields,
          loadProfileConfig: vi.fn(async () => undefined),
          applyConfigPatch: vi.fn(),
          replaceConfig,
        }),
      { initialProps: { editingProfile: currentProfile } },
    );
    const queuedWriter = result.current.saveConfigField;

    act(() => void queuedWriter("target_fps", 90));
    currentProfile = "second-game";
    rerender({ editingProfile: currentProfile });
    await act(async () => {
      await vi.advanceTimersByTimeAsync(PROFILE_CONFIG_SAVE_DELAY_MS);
    });

    expect(updateProfileConfigFields).toHaveBeenCalledWith("first-game", {
      target_fps: 90,
    });
    expect(replaceConfig).not.toHaveBeenCalled();
  });

  test("keeps queued writes bound to their power mode", async () => {
    let currentMode = "handheld";
    const replaceConfig = vi.fn();
    const updateProfileConfigFields = vi.fn(async (_profile, changes) => ({
      success: true,
      config: { ...getDefaults(), ...changes },
      message: "",
      error: null,
    }));
    const { result, rerender } = renderHook(
      ({ mode }) =>
        useProfileConfigWriter({
          editingProfile: "game",
          editingPowerMode: mode,
          getEditingProfile: () => "game",
          getEditingPowerMode: () => currentMode,
          updateProfileConfigFields,
          loadProfileConfig: vi.fn(async () => undefined),
          applyConfigPatch: vi.fn(),
          replaceConfig,
        }),
      { initialProps: { mode: currentMode } },
    );
    act(() => void result.current.saveConfigField("target_fps", 60));
    currentMode = "docked";
    rerender({ mode: currentMode });
    act(() => void result.current.saveConfigField("target_fps", 144));
    await act(async () => {
      await vi.advanceTimersByTimeAsync(PROFILE_CONFIG_SAVE_DELAY_MS);
    });
    expect(updateProfileConfigFields).toHaveBeenNthCalledWith(
      1,
      "game",
      { target_fps: 60 },
      "handheld",
    );
    expect(replaceConfig).not.toHaveBeenCalled();
    await act(async () => {
      await vi.advanceTimersByTimeAsync(PROFILE_CONFIG_SAVE_DELAY_MS);
    });
    expect(updateProfileConfigFields).toHaveBeenNthCalledWith(
      2,
      "game",
      { target_fps: 144 },
      "docked",
    );
    expect(replaceConfig).toHaveBeenCalledOnce();
    expect(replaceConfig.mock.calls[0][0].target_fps).toBe(144);
  });

  test("flushes the final queued patch when Decky unmounts the panel", async () => {
    const updateProfileConfigFields = vi.fn().mockResolvedValue({
      success: true,
      config: { ...getDefaults(), scaling_sharpness: 0.9 },
      message: "updated",
      error: null,
    });
    const { result, unmount } = renderHook(() =>
      useProfileConfigWriter({
        editingProfile: "game",
        getEditingProfile: () => "game",
        updateProfileConfigFields,
        loadProfileConfig: vi.fn(async () => undefined),
        applyConfigPatch: vi.fn(),
        replaceConfig: vi.fn(),
      }),
    );

    act(() => void result.current.saveConfigField("scaling_sharpness", 0.9));
    unmount();
    await act(async () => Promise.resolve());

    expect(updateProfileConfigFields).toHaveBeenCalledOnce();
    expect(updateProfileConfigFields).toHaveBeenCalledWith("game", {
      scaling_sharpness: 0.9,
    });
    vi.advanceTimersByTime(PROFILE_CONFIG_SAVE_DELAY_MS);
    expect(updateProfileConfigFields).toHaveBeenCalledOnce();
  });

  test("uses the update response and reads the profile only for recovery", async () => {
    const loadProfileConfig = vi.fn(async () => undefined);
    const replaceConfig = vi.fn();
    const updateProfileConfigFields = vi
      .fn()
      .mockResolvedValueOnce({
        success: true,
        config: { ...getDefaults(), performance_mode: true },
        message: "updated",
        error: null,
      })
      .mockResolvedValueOnce({
        success: false,
        config: null,
        message: "failed",
        error: "simulated failure",
      });
    const { result } = renderHook(() =>
      useProfileConfigWriter({
        editingProfile: "mako",
        getEditingProfile: () => "mako",
        updateProfileConfigFields,
        loadProfileConfig,
        applyConfigPatch: vi.fn(),
        replaceConfig,
      }),
    );

    act(() => void result.current.saveConfigField("performance_mode", true));
    await act(async () => {
      await vi.advanceTimersByTimeAsync(PROFILE_CONFIG_SAVE_DELAY_MS);
    });
    expect(replaceConfig).toHaveBeenCalledOnce();
    expect(loadProfileConfig).not.toHaveBeenCalled();

    act(() => void result.current.saveConfigField("performance_mode", false));
    await act(async () => {
      await vi.advanceTimersByTimeAsync(PROFILE_CONFIG_SAVE_DELAY_MS);
    });
    expect(loadProfileConfig).toHaveBeenCalledOnce();
    expect(loadProfileConfig).toHaveBeenCalledWith("mako");
  });
});
