import { beforeEach, describe, expect, test, vi } from "vitest";

const { callableMock } = vi.hoisted(() => ({
  callableMock: vi.fn((method: string) =>
    vi.fn((...args: unknown[]) => Promise.resolve({ method, args })),
  ),
}));

vi.mock("@decky/api", () => ({ callable: callableMock }));

describe("Decky RPC contract", () => {
  beforeEach(() => {
    vi.resetModules();
    callableMock.mockClear();
  });

  test("registers every frontend operation under its backend method name", async () => {
    await import("../../src/api/makoApi");

    expect(callableMock.mock.calls.map(([method]) => method)).toEqual([
      "get_shader_parameters",
      "set_shader_parameters",
      "install_mako",
      "uninstall_mako",
      "check_mako_installed",
      "get_mako_fg_shader_status",
      "prepare_mako_fg_shaders",
      "check_lossless_scaling_dll",
      "check_scaling_model",
      "check_frame_generation_model",
      "request_frame_recording",
      "get_frame_recording_status",
      "get_mako_config",
      "get_profile_config",
      "reload_profile_shaders",
      "add_profile_shader",
      "delete_profile_shaders",
      "get_runtime_status",
      "set_steam_frame_limit",
      "get_remote_play_status",
      "install_remote_play_override",
      "remove_remote_play_override",
      "get_launch_option",
      "check_fgmod_directory",
      "check_flatpak_extension_status",
      "install_flatpak_extension",
      "uninstall_flatpak_extension",
      "get_flatpak_apps",
      "set_flatpak_app_override",
      "remove_flatpak_app_override",
      "update_mako_config",
      "get_profiles",
      "create_profile",
      "delete_profile",
      "rename_profile",
      "capture_game_profile",
      "set_current_profile",
      "sync_current_profile",
      "update_profile_config",
      "update_profile_config_fields",
      "set_profile_power_modes",
      "reset_profile_config",
    ]);
  });

  test("preserves optional discovery while forwarding an explicit DLL path", async () => {
    const api = await import("../../src/api/makoApi");
    await api.checkLosslessScalingDll();
    await api.checkLosslessScalingDll("/library/owned.dll");
    const index = callableMock.mock.calls.findIndex(
      ([method]) => method === "check_lossless_scaling_dll",
    );
    const binding = callableMock.mock.results[index]?.value as ReturnType<
      typeof vi.fn
    >;
    expect(binding.mock.calls).toEqual([[], ["/library/owned.dll"]]);
  });

  test("forwards the LSFG model only when the caller names it", async () => {
    const api = await import("../../src/api/makoApi");
    await api.checkFrameGenerationModel("/library/owned.dll", true);
    await api.checkFrameGenerationModel("/library/owned.dll", false, "lsfg-next");
    const index = callableMock.mock.calls.findIndex(
      ([method]) => method === "check_frame_generation_model",
    );
    const binding = callableMock.mock.results[index]?.value as ReturnType<
      typeof vi.fn
    >;
    expect(binding.mock.calls).toEqual([
      ["/library/owned.dll", true],
      ["/library/owned.dll", false, "lsfg-next"],
    ]);
  });

  test("forwards a complete configuration object without reshaping it", async () => {
    const api = await import("../../src/api/makoApi");
    const config = (
      await import("../../src/config/configSchema")
    ).getDefaults();

    await api.updateMakoConfigFromObject(config);

    const updateIndex = callableMock.mock.calls.findIndex(
      ([method]) => method === "update_mako_config",
    );
    const updateBinding = callableMock.mock.results[updateIndex]
      ?.value as ReturnType<typeof vi.fn>;
    expect(updateBinding).toHaveBeenCalledWith(config);
  });

  test("forwards a profile field patch without expanding stale defaults", async () => {
    const api = await import("../../src/api/makoApi");
    const changes = { target_fps: 90 };

    await api.updateProfileConfigFields("game-profile", changes);

    const updateIndex = callableMock.mock.calls.findIndex(
      ([method]) => method === "update_profile_config_fields",
    );
    const updateBinding = callableMock.mock.results[updateIndex]
      ?.value as ReturnType<typeof vi.fn>;
    expect(updateBinding).toHaveBeenCalledWith("game-profile", changes);
  });
});
