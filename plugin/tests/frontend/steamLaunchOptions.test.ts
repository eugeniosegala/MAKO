import { afterEach, describe, expect, test, vi } from "vitest";
import { PER_GAME_WRAPPER_FLATPAK_APP_IDS } from "../../src/config/configSchema";
import {
  addMakoLaunchOption,
  analyzeLaunchOptions,
  filterGames,
  getInstalledGames,
  isSteamLaunchOptionApiAvailable,
  makoWrapperCommand,
  removeMakoLaunchOption,
  shortcutSetupFor,
  watchGameLaunchDetails,
  writeGameLaunchOptions,
} from "../../src/api/steamLaunchOptions";

const MAKO = "/home/deck/.local/bin/mako-run %command%";
const globals = globalThis as Record<string, unknown>;

afterEach(() => {
  delete globals.SteamClient;
  delete globals.collectionStore;
});

describe("Steam launch option editing", () => {
  const WRAPPER = "/home/deck/.local/bin/mako-run";

  test("extracts the wrapper from the Decky launch option", () => {
    expect(makoWrapperCommand(MAKO)).toBe(WRAPPER);
    expect(makoWrapperCommand("'/home/my deck/mako-run' %command%")).toBe(
      "'/home/my deck/mako-run'",
    );
  });

  test.each([
    ["", MAKO],
    ["%command%", MAKO],
    ["  %command%  ", MAKO],
    // Without %command%, Steam appends the options to the game command.
    ["-dx11 -novid", `${MAKO} -dx11 -novid`],
    ["--diagnostics", `${MAKO} --diagnostics`],
    ["%command% -dx11", `${MAKO} -dx11`],
    ["PROTON_LOG=1 %command%", `PROTON_LOG=1 ${MAKO}`],
    ["mangohud %command%", `mangohud ${MAKO}`],
    ["MANGOHUD=1 gamemoderun %command%", `MANGOHUD=1 gamemoderun ${MAKO}`],
    ["~/fgmod/fgmod %command%", `~/fgmod/fgmod ${MAKO}`],
    [
      "gamescope -W 1280 -H 800 -f -- %command%",
      `gamescope -W 1280 -H 800 -f -- ${MAKO}`,
    ],
    // A final env keeps its values nearest the game, after MAKO's own.
    [
      "env MANGOHUD_CONFIGFILE=/home/deck/game.conf %command%",
      `${WRAPPER} env MANGOHUD_CONFIGFILE=/home/deck/game.conf %command%`,
    ],
    [
      "PROTON_LOG=1 mangohud env DXVK_HUD=fps %command% -dx11",
      `PROTON_LOG=1 mangohud ${WRAPPER} env DXVK_HUD=fps %command% -dx11`,
    ],
    ["env %command%", `env ${MAKO}`],
    // Other characters, including doubled spaces inside quotes, stay unchanged.
    [
      'vblank_mode=0 %command% -e "/roms/Star  Fox (USA).iso"',
      `vblank_mode=0 ${MAKO} -e "/roms/Star  Fox (USA).iso"`,
    ],
    [
      "DXVK_ASYNC=1  WINEDLLOVERRIDES='dxgi=n,b' %command%  -windowed",
      `DXVK_ASYNC=1  WINEDLLOVERRIDES='dxgi=n,b' ${MAKO}  -windowed`,
    ],
    [
      "echo starting; %command% > /tmp/game.log 2>&1",
      `echo starting; ${MAKO} > /tmp/game.log 2>&1`,
    ],
  ])("adds MAKO to %j", (existing, expected) => {
    expect(addMakoLaunchOption(existing, MAKO)).toBe(expected);
    expect(analyzeLaunchOptions(expected)).toMatchObject({
      editable: true,
      enabled: true,
    });
    // Removal restores the original, except that a bare "%command% <plain
    // arguments>" returns as the arguments alone, which Steam runs the same way.
    const trimmed = existing.trim();
    const restored = /^%command%(\s|$)/.test(trimmed)
      ? trimmed.slice("%command%".length).trim()
      : trimmed;
    expect(removeMakoLaunchOption(expected)).toBe(restored);
  });

  test("uses the quoted wrapper path the backend returns", () => {
    expect(
      addMakoLaunchOption(
        "PROTON_LOG=1 %command%",
        "'/home/my deck/mako-run' %command%",
      ),
    ).toBe("PROTON_LOG=1 '/home/my deck/mako-run' %command%");
  });

  test("keeps an existing MAKO or standalone Renderer launch option", () => {
    for (const options of [
      `${MAKO} -dx11`,
      "~/.local/bin/mako-launch %command%",
      `${WRAPPER} mangohud %command%`,
      `MAKO_PRESENT_DIAGNOSTICS=1 ${WRAPPER} /opt/select-renderer %command%`,
    ])
      expect(addMakoLaunchOption(options, MAKO)).toBe(options);
  });

  test.each([
    [MAKO, ""],
    [`${MAKO} -dx11`, "-dx11"],
    [`${MAKO} --diagnostics`, "--diagnostics"],
    [`${MAKO} +joystick 1 +cl_rumblescale 1`, "+joystick 1 +cl_rumblescale 1"],
    [
      `MAKO_PRESENT_DIAGNOSTICS=1 ${WRAPPER} %command% +joystick 1`,
      "MAKO_PRESENT_DIAGNOSTICS=1 %command% +joystick 1",
    ],
    [
      `MAKO_PRESENT_DIAGNOSTICS=1 ${WRAPPER} /home/deck/.config/mako-render/select-renderer %command%`,
      "MAKO_PRESENT_DIAGNOSTICS=1 /home/deck/.config/mako-render/select-renderer %command%",
    ],
    ["'/home/my deck/mako-run' %command% -novid", "-novid"],
    // Arguments a shell would read differently keep their explicit %command%.
    [`${MAKO} -e "/roms/Star  Fox.iso"`, '%command% -e "/roms/Star  Fox.iso"'],
    ['"/home/my deck/mako-run" %command%', ""],
    ["/home/my\\ deck/mako-run %command%", ""],
    ["~/.local/bin/mako-launch %command%", ""],
    ["$HOME/.local/bin/mako-run %command%", ""],
    [`${WRAPPER} mangohud %command%`, "mangohud %command%"],
    [`${WRAPPER}  ${WRAPPER} %command%`, ""],
    ["-dx11", "-dx11"],
    // A wrapper name after %command% is a game argument, not MAKO.
    [`%command% ${WRAPPER}`, `%command% ${WRAPPER}`],
  ])("removes MAKO from %j", (existing, expected) => {
    expect(removeMakoLaunchOption(existing)).toBe(expected);
  });

  test("does not mistake similar commands, values or arguments for MAKO", () => {
    for (const options of [
      "/opt/mako-runner %command%",
      "~/lsfg %command%",
      "~/.local/bin/lsfg-vk-experimental %command%",
      "WRAPPER=/opt/mako-run %command%",
      "--wrapper=/opt/mako-run %command%",
      "%command% /home/deck/.local/bin/mako-run",
      "/home/deck/.local/bin/mako-run",
    ])
      expect(analyzeLaunchOptions(options).enabled).toBe(false);
    expect(analyzeLaunchOptions("mako-run %command%").enabled).toBe(true);
  });

  test("restores arguments-only options exactly after turning MAKO on and off", () => {
    for (const options of [
      "--diagnostics",
      "-novid -dx11",
      "+joystick 1",
      "",
    ]) {
      const added = addMakoLaunchOption(options, MAKO);
      expect(added).toBe(`${MAKO}${options ? ` ${options}` : ""}`);
      expect(removeMakoLaunchOption(added ?? "")).toBe(options);
    }
  });

  test("leaves options untouched when there is no MAKO command to remove", () => {
    for (const options of [
      "%command% -dx11",
      `%command% ${WRAPPER}`,
      "PROTON_LOG=1 %command%",
    ])
      expect(removeMakoLaunchOption(options)).toBe(options);
  });

  test.each([
    'bash -c "%command%"',
    "'%command%'",
    "%command% %command%",
    "--exec=%command%",
    "FOO=$(nproc) %command%",
    "$(echo %command%)",
    "`echo` %command%",
    "( %command% )",
    'PROTON_LOG="1 %command%',
    `bash -c '${WRAPPER} %command%'`,
  ])("leaves %j to manual editing", (options) => {
    expect(analyzeLaunchOptions(options).editable).toBe(false);
    expect(addMakoLaunchOption(options, MAKO)).toBeNull();
    expect(removeMakoLaunchOption(options)).toBeNull();
  });

  test.each([
    '-e "/roms/Star Fox.iso"',
    "-x $HOME",
    "+exec autoexec.cfg; quit",
    'run com.heroicgameslauncher.hgl "heroic://launch?appName=1&runner=gog"',
  ])(
    "does not add MAKO in front of shell-sensitive game arguments %j",
    (options) => {
      // A shell would read these differently once %command% is in front of them.
      expect(analyzeLaunchOptions(options).editable).toBe(false);
      expect(addMakoLaunchOption(options, MAKO)).toBeNull();
      expect(removeMakoLaunchOption(options)).toBe(options);
    },
  );

  test("reports MangoHud and vkBasalt that MAKO's wrapper manages instead", () => {
    for (const options of [
      "mangohud %command%",
      "/usr/bin/mangohud --dlsym %command%",
      "MANGOHUD=1 %command%",
      `ENABLE_VKBASALT=1 ${MAKO}`,
    ])
      expect(analyzeLaunchOptions(options).externalLayers).toBe(true);
    for (const options of [
      "MANGOHUD=0 %command%",
      "%command% mangohud",
      "mangohud",
      "MANGOHUD_CONFIGFILE=/home/deck/game.conf %command%",
    ])
      expect(analyzeLaunchOptions(options).externalLayers).toBe(false);
  });
});

describe("Steam client bindings", () => {
  const steamGame = { appId: 10, name: "alpha", isShortcut: false };
  const shortcut = { appId: 3000000000, name: "Emulator", isShortcut: true };

  test("lists installed Steam games and non-Steam shortcuts, sorted by name", () => {
    globals.collectionStore = {
      localGamesCollection: {
        allApps: [
          { appid: 20, display_name: "Zeta", app_type: 1 },
          { appid: 10, display_name: "alpha", app_type: 1 },
          { appid: 1493710, display_name: "Proton Experimental", app_type: 4 },
          { appid: 20, display_name: "Zeta", app_type: 1 },
        ],
      },
      deckDesktopApps: {
        allApps: [
          {
            appid: 3000000000,
            display_name: "Emulator",
            app_type: 1073741824,
          },
          { appid: 40, display_name: "Mod", BIsShortcut: () => true },
        ],
      },
    };

    expect(getInstalledGames()).toEqual([
      { appId: 10, name: "alpha", isShortcut: false },
      { appId: 3000000000, name: "Emulator", isShortcut: true },
      { appId: 40, name: "Mod", isShortcut: true },
      { appId: 20, name: "Zeta", isShortcut: false },
    ]);
  });

  test("returns no games when Steam's collection store is unavailable", () => {
    expect(getInstalledGames()).toEqual([]);
  });

  test("filters games by name, ignoring case and spaces around the query", () => {
    const games = [
      steamGame,
      shortcut,
      { appId: 20, name: "Zeta", isShortcut: false },
    ];
    expect(filterGames(games, "  EMU ")).toEqual([shortcut]);
    expect(filterGames(games, "")).toBe(games);
    expect(filterGames(games, "missing")).toEqual([]);
  });

  test.each([
    ["/home/deck/.local/bin/mako-run", "", "target"],
    ['"/home/deck/.local/bin/mako-run" "/usr/bin/flatpak"', "", "target"],
    ['"/usr/bin/flatpak"', "run org.libretro.RetroArch", "flatpak"],
    // Steam's own shortcut for a Flatpak app puts options before the app ID.
    [
      '"/usr/bin/flatpak"',
      "run --branch=stable --arch=x86_64 --command=retroarch --file-forwarding org.libretro.RetroArch @@u @@",
      "flatpak",
    ],
    ["flatpak", "", "flatpak"],
    // Flatpak's exported launchers, for user and system installations.
    [
      '"/home/deck/.local/share/flatpak/exports/bin/org.ppsspp.PPSSPP"',
      '"/roms/game.iso"',
      "flatpak",
    ],
    ["/var/lib/flatpak/exports/bin/io.mpv.Mpv", "", "flatpak"],
    [
      "/var/lib/flatpak/exports/bin/com.heroicgameslauncher.hgl",
      '--no-gui "heroic://launch/gog/1"',
      "launcher",
    ],
    // Option values without dots are never mistaken for the app ID.
    [
      "flatpak",
      "run --branch stable --arch x86_64 com.heroicgameslauncher.hgl",
      "launcher",
    ],
    [
      '"flatpak"',
      'run com.heroicgameslauncher.hgl --no-gui "heroic://launch?appName=1"',
      "launcher",
    ],
    ['"flatpak"', "run net.lutris.Lutris lutris:rungameid/12", "launcher"],
    ['"/home/deck/Applications/Heroic-2.15.AppImage"', "", "launcher"],
    ["/usr/bin/lutris", "lutris:rungameid/12", "launcher"],
    // A game Heroic installed but Steam starts directly takes launch options.
    ['"/home/deck/Games/Heroic/Witcher3/bin/witcher3.exe"', "", undefined],
    ['"/home/deck/Games/play.sh"', "", undefined],
    // A script that runs flatpak itself is invisible to Steam's shortcut data.
    [
      '"/home/deck/Emulation/tools/launchers/retroarch.sh"',
      "-L core.so",
      undefined,
    ],
    ["/home/deck/Games/game.exe", "-windowed", undefined],
    [undefined, "", undefined],
  ])("classifies shortcut target %j with %j", (exe, options, expected) => {
    expect(shortcutSetupFor(exe, options)).toBe(expected);
  });

  test("sends every per-game wrapper Flatpak in MAKO's shared list to its launcher", () => {
    expect(PER_GAME_WRAPPER_FLATPAK_APP_IDS.length).toBeGreaterThan(0);
    for (const appId of PER_GAME_WRAPPER_FLATPAK_APP_IDS) {
      expect(shortcutSetupFor('"/usr/bin/flatpak"', `run ${appId}`)).toBe(
        "launcher",
      );
      expect(
        shortcutSetupFor(`/var/lib/flatpak/exports/bin/${appId}`, ""),
      ).toBe("launcher");
    }
  });

  test("requires every Steam launch-option function", () => {
    globals.SteamClient = {
      Apps: { RegisterForAppDetails: vi.fn(), SetAppLaunchOptions: vi.fn() },
    };
    expect(isSteamLaunchOptionApiAvailable()).toBe(false);
    (
      globals.SteamClient as { Apps: Record<string, unknown> }
    ).Apps.SetShortcutLaunchOptions = vi.fn();
    expect(isSteamLaunchOptionApiAvailable()).toBe(true);
  });

  test("reports every details update until stopped and ignores replies without options", () => {
    const unregister = vi.fn();
    const callbacks = new Map<number, (details: unknown) => void>();
    globals.SteamClient = {
      Apps: {
        RegisterForAppDetails: (
          appId: number,
          callback: (details: unknown) => void,
        ) => {
          callbacks.set(appId, callback);
          return { unregister };
        },
      },
    };
    const steamUpdates = vi.fn();
    const shortcutUpdates = vi.fn();
    const stopSteam = watchGameLaunchDetails(steamGame, steamUpdates);
    watchGameLaunchDetails(shortcut, shortcutUpdates);

    callbacks.get(10)?.(null);
    callbacks.get(10)?.({});
    callbacks.get(10)?.({ strLaunchOptions: "-dx11" });
    callbacks.get(10)?.({ strLaunchOptions: MAKO });
    callbacks.get(3000000000)?.({
      strLaunchOptions: "ignored",
      strShortcutLaunchOptions: "%command% --fullscreen",
      strShortcutExe: '"/usr/bin/flatpak"',
    });
    stopSteam();
    callbacks.get(10)?.({ strLaunchOptions: "after stop" });

    expect(steamUpdates.mock.calls).toEqual([
      [{ launchOptions: "-dx11" }],
      [{ launchOptions: MAKO }],
    ]);
    expect(shortcutUpdates).toHaveBeenCalledWith({
      launchOptions: "%command% --fullscreen",
      shortcutSetup: "flatpak",
    });
    expect(unregister).toHaveBeenCalledOnce();
  });

  test("refuses to watch without Steam's details API", () => {
    expect(() => watchGameLaunchDetails(steamGame, vi.fn())).toThrow();
  });

  test("writes Steam games and shortcuts through their own setters", () => {
    const SetAppLaunchOptions = vi.fn();
    const SetShortcutLaunchOptions = vi.fn();
    globals.SteamClient = {
      Apps: { SetAppLaunchOptions, SetShortcutLaunchOptions },
    };
    writeGameLaunchOptions(steamGame, MAKO);
    writeGameLaunchOptions(shortcut, MAKO);
    expect(SetAppLaunchOptions).toHaveBeenCalledWith(10, MAKO);
    expect(SetShortcutLaunchOptions).toHaveBeenCalledWith(3000000000, MAKO);

    delete globals.SteamClient;
    expect(() => writeGameLaunchOptions(steamGame, MAKO)).toThrow();
  });
});
