import React from "react";
import {
  act,
  cleanup,
  fireEvent,
  render,
  screen,
} from "@testing-library/react";
import { afterEach, beforeEach, describe, expect, test, vi } from "vitest";

const mocks = vi.hoisted(() => ({
  getLaunchOption: vi.fn(),
  showErrorToast: vi.fn(),
  router: { MainRunningApp: undefined as { appid: number } | undefined },
}));

vi.mock("@decky/ui", () => ({
  ModalRoot: ({ children }: { children: React.ReactNode }) => (
    <div>{children}</div>
  ),
  DialogBody: ({ children }: { children: React.ReactNode }) => (
    <div>{children}</div>
  ),
  DialogHeader: ({ children }: { children: React.ReactNode }) => (
    <h1>{children}</h1>
  ),
  DialogControlsSection: ({ children }: { children: React.ReactNode }) => (
    <div>{children}</div>
  ),
  PanelSectionRow: ({ children }: { children: React.ReactNode }) => (
    <div>{children}</div>
  ),
  Focusable: ({ children }: { children: React.ReactNode }) => (
    <div>{children}</div>
  ),
  ButtonItem: ({
    children,
    onClick,
    disabled,
  }: {
    children: React.ReactNode;
    onClick?: () => void;
    disabled?: boolean;
  }) => (
    <button onClick={onClick} disabled={disabled}>
      {children}
    </button>
  ),
  Toggle: ({
    value,
    disabled,
    onChange,
  }: {
    value: boolean;
    disabled?: boolean;
    onChange?: (value: boolean) => void;
  }) => (
    <button
      aria-label="Game launch option toggle"
      disabled={disabled}
      onClick={() => onChange?.(!value)}
    >
      {value ? "On" : "Off"}
    </button>
  ),
  TextField: ({
    placeholder,
    value,
    onChange,
  }: {
    placeholder: string;
    value: string;
    onChange: (event: { target: { value: string } }) => void;
  }) => <input placeholder={placeholder} value={value} onChange={onChange} />,
  Spinner: () => <span role="progressbar" />,
  Router: mocks.router,
}));
vi.mock("../../src/api/makoApi", () => ({
  DEFAULT_STEAM_LAUNCH_OPTION: "/home/deck/.local/bin/mako-run %command%",
  getLaunchOption: mocks.getLaunchOption,
}));
vi.mock("../../src/utils/toastUtils", () => ({
  showErrorToast: mocks.showErrorToast,
}));
vi.mock("../../src/i18n/i18n", () => ({
  default: (
    _key: string,
    fallback: string,
    replacements: Record<string, string> = {},
  ) =>
    Object.entries(replacements).reduce(
      (text, [name, value]) => text.split(`{${name}}`).join(value),
      fallback,
    ),
}));

import { LaunchOptionGamesModal } from "../../src/components/LaunchOptionGamesModal";

const MAKO = "/home/deck/.local/bin/mako-run %command%";
const globals = globalThis as Record<string, unknown>;
const SHORTCUT_TYPE = 1073741824;
const SHORTCUTS: Record<number, { name: string; exe: string }> = {
  900: { name: "Emulator", exe: "/home/deck/Games/emulator.AppImage" },
  901: { name: "Flatpak App", exe: '"/usr/bin/flatpak"' },
  902: { name: "Heroic Game", exe: '"flatpak"' },
  903: { name: "EmuDeck Game", exe: "/home/deck/.local/bin/mako-run" },
};

let stored: Record<number, string>;
let steamConfirmsWrites: boolean;
let unreadable: Set<number>;
let listeners: Map<number, Set<(details: Record<string, string>) => void>>;
let setLaunchOptions: ReturnType<typeof vi.fn>;
let setShortcutLaunchOptions: ReturnType<typeof vi.fn>;

function detailsFor(appId: number): Record<string, string> {
  const shortcut = SHORTCUTS[appId];
  return shortcut
    ? {
        strLaunchOptions: stored[appId],
        strShortcutLaunchOptions: stored[appId],
        strShortcutExe: shortcut.exe,
      }
    : { strLaunchOptions: stored[appId] };
}

/** Change a game's options the way Steam does: store them, then notify every watcher. */
function steamChanges(appId: number, options: string) {
  stored[appId] = options;
  listeners.get(appId)?.forEach((listener) => listener(detailsFor(appId)));
}

function installSteam(apps: { appid: number; display_name: string }[]) {
  globals.collectionStore = {
    localGamesCollection: {
      allApps: [
        ...apps.map((app) => ({ ...app, app_type: 1 })),
        ...Object.entries(SHORTCUTS).map(([appid, shortcut]) => ({
          appid: Number(appid),
          display_name: shortcut.name,
          app_type: SHORTCUT_TYPE,
        })),
      ],
    },
  };
  const save = (appId: number, options: string) => {
    if (steamConfirmsWrites) steamChanges(appId, options);
  };
  setLaunchOptions = vi.fn(save);
  setShortcutLaunchOptions = vi.fn(save);
  globals.SteamClient = {
    Apps: {
      RegisterForAppDetails: (
        appId: number,
        callback: (details: Record<string, string>) => void,
      ) => {
        if (unreadable.has(appId)) throw new Error("details unavailable");
        const set = listeners.get(appId) ?? new Set();
        set.add(callback);
        listeners.set(appId, set);
        callback(detailsFor(appId));
        return { unregister: () => set.delete(callback) };
      },
      SetAppLaunchOptions: setLaunchOptions,
      SetShortcutLaunchOptions: setShortcutLaunchOptions,
    },
  };
}

function toggles() {
  return screen.getAllByLabelText(
    "Game launch option toggle",
  ) as HTMLButtonElement[];
}

const GAME_NAMES =
  /^(Alpha|Beta|Delta|Epsilon|Gamma|Emulator|Flatpak App|Heroic Game|EmuDeck Game)$/;

function toggleFor(name: string) {
  const names = screen
    .getAllByText(GAME_NAMES)
    .map((element) => element.firstChild?.textContent);
  return toggles()[names.indexOf(name)];
}

describe("LaunchOptionGamesModal", () => {
  beforeEach(() => {
    vi.clearAllMocks();
    window.SP_REACT = React;
    mocks.getLaunchOption.mockResolvedValue({ launch_option: MAKO });
    mocks.router.MainRunningApp = undefined;
    steamConfirmsWrites = true;
    unreadable = new Set();
    listeners = new Map();
    stored = {
      10: "",
      20: `${MAKO} -dx11`,
      30: "PROTON_LOG=1 %command%",
      900: "",
      901: "run org.libretro.RetroArch",
      902: 'run com.heroicgameslauncher.hgl --no-gui "heroic://launch?appName=1"',
      903: "run org.DolphinEmu.dolphin-emu -b",
      40: 'bash -c "%command%"',
      50: "mangohud %command%",
    };
    installSteam([
      { appid: 10, display_name: "Alpha" },
      { appid: 20, display_name: "Beta" },
      { appid: 30, display_name: "Gamma" },
      { appid: 40, display_name: "Delta" },
      { appid: 50, display_name: "Epsilon" },
    ]);
  });

  afterEach(() => {
    vi.useRealTimers();
    cleanup();
    delete globals.SteamClient;
    delete globals.collectionStore;
  });

  test("lists every game with its current MAKO state and offers no bulk changes", async () => {
    render(<LaunchOptionGamesModal rendererInstalled />);

    expect(await screen.findByText("Installed Games (9)")).toBeTruthy();
    const states = Object.fromEntries(
      [
        "Alpha",
        "Beta",
        "Gamma",
        "Emulator",
        "Flatpak App",
        "Heroic Game",
        "EmuDeck Game",
      ].map((name) => [name, toggleFor(name).textContent]),
    );
    expect(states).toEqual({
      Alpha: "Off",
      Beta: "On",
      Gamma: "Off",
      Emulator: "Off",
      "Flatpak App": "Off",
      "Heroic Game": "Off",
      "EmuDeck Game": "On",
    });
    expect(screen.getAllByText("Non-Steam")).toHaveLength(4);
    expect(screen.getAllByText("No launch options")).toHaveLength(2);
    expect(screen.getByText("PROTON_LOG=1 %command%")).toBeTruthy();
    expect(screen.queryByText(/All Games|Shown Games/)).toBeNull();
  });

  test("adds and removes MAKO for one game while keeping its other options", async () => {
    render(<LaunchOptionGamesModal rendererInstalled />);
    await screen.findByText("Gamma");

    fireEvent.click(toggleFor("Gamma"));
    expect(setLaunchOptions).toHaveBeenLastCalledWith(
      30,
      `PROTON_LOG=1 ${MAKO}`,
    );
    expect(await screen.findByText(`PROTON_LOG=1 ${MAKO}`)).toBeTruthy();
    expect(toggleFor("Gamma").textContent).toBe("On");

    fireEvent.click(toggleFor("Beta"));
    expect(setLaunchOptions).toHaveBeenLastCalledWith(20, "-dx11");
    expect(await screen.findByText("-dx11")).toBeTruthy();
    expect(mocks.showErrorToast).not.toHaveBeenCalled();
  });

  test("edits Steam's latest options when they change while the dialog is open", async () => {
    render(<LaunchOptionGamesModal rendererInstalled />);
    await screen.findByText("Alpha");

    act(() => steamChanges(10, "-novid"));
    expect(await screen.findByText("-novid")).toBeTruthy();
    fireEvent.click(toggleFor("Alpha"));

    expect(setLaunchOptions).toHaveBeenLastCalledWith(10, `${MAKO} -novid`);
  });

  test("restores the shown state and reports a change Steam does not confirm", async () => {
    render(<LaunchOptionGamesModal rendererInstalled />);
    await screen.findByText("Alpha");
    steamConfirmsWrites = false;
    vi.useFakeTimers();

    fireEvent.click(toggleFor("Alpha"));
    expect(toggleFor("Alpha").textContent).toBe("On");
    expect(toggleFor("Alpha").disabled).toBe(true);
    act(() => vi.advanceTimersByTime(4100));

    expect(mocks.showErrorToast).toHaveBeenCalledWith(
      "Could not update launch options",
      "Steam did not confirm the change",
    );
    expect(toggleFor("Alpha").textContent).toBe("Off");
    expect(toggleFor("Alpha").disabled).toBe(false);
  });

  test("reports a setter failure without changing the game", async () => {
    render(<LaunchOptionGamesModal rendererInstalled />);
    await screen.findByText("Alpha");
    setLaunchOptions.mockImplementationOnce(() => {
      throw new Error("setter failed");
    });

    fireEvent.click(toggleFor("Alpha"));

    expect(mocks.showErrorToast).toHaveBeenCalledWith(
      "Could not update launch options",
      "setter failed",
    );
    expect(toggleFor("Alpha").textContent).toBe("Off");
    expect(stored[10]).toBe("");
  });

  test("puts the running game first and never edits unreadable games", async () => {
    mocks.router.MainRunningApp = { appid: 30 };
    unreadable.add(10);
    render(<LaunchOptionGamesModal rendererInstalled />);

    expect(
      await screen.findByText("Running now: restart the game to apply changes"),
    ).toBeTruthy();
    const names = screen
      .getAllByText(/^(Alpha|Beta|Delta|Gamma)$/)
      .map((element) => element.firstChild?.textContent);
    expect(names).toEqual(["Gamma", "Alpha", "Beta", "Delta"]);
    expect(screen.getByText("Launch options could not be read")).toBeTruthy();
    expect(toggleFor("Alpha").disabled).toBe(true);
  });

  test("sets non-Steam shortcuts through Steam's shortcut launch options", async () => {
    render(<LaunchOptionGamesModal rendererInstalled />);
    await screen.findByText("Emulator");

    fireEvent.click(toggleFor("Emulator"));
    expect(setShortcutLaunchOptions).toHaveBeenCalledWith(900, MAKO);
    expect(setLaunchOptions).not.toHaveBeenCalled();
  });

  test("keeps Flatpak and Heroic shortcuts on the launcher setup path", async () => {
    render(<LaunchOptionGamesModal rendererInstalled />);

    expect(
      await screen.findByText(
        "Flatpak shortcut: set it up with Flatpak Setup and the launcher setup guide",
      ),
    ).toBeTruthy();
    expect(
      screen.getByText(
        "Launcher shortcut: add MAKO in Heroic or Lutris as shown in the launcher setup guide",
      ),
    ).toBeTruthy();
    expect(toggleFor("Flatpak App").disabled).toBe(true);
    expect(toggleFor("Heroic Game").disabled).toBe(true);
  });

  test("shows shortcuts that run MAKO from their Target as on without editing them", async () => {
    render(<LaunchOptionGamesModal rendererInstalled />);
    await screen.findByText("EmuDeck Game");

    expect(toggleFor("EmuDeck Game").textContent).toBe("On");
    expect(toggleFor("EmuDeck Game").disabled).toBe(true);
    expect(
      screen.getByText(
        "MAKO runs from this shortcut's Target; change it in Steam Properties > Shortcut",
      ),
    ).toBeTruthy();
  });

  test("only turns games off while MAKO Renderer is not installed", async () => {
    render(<LaunchOptionGamesModal rendererInstalled={false} />);

    expect(
      await screen.findByText(
        "Install MAKO Renderer before adding MAKO to a game. Games that already use it can still be turned off.",
      ),
    ).toBeTruthy();
    expect(toggleFor("Alpha").disabled).toBe(true);
    expect(toggleFor("Emulator").disabled).toBe(true);

    fireEvent.click(toggleFor("Beta"));
    expect(setLaunchOptions).toHaveBeenCalledWith(20, "-dx11");
  });

  test("leaves launch options it cannot edit safely to Steam Properties", async () => {
    render(<LaunchOptionGamesModal rendererInstalled />);
    await screen.findByText("Delta");

    expect(
      screen.getByText(
        "MAKO cannot place its command safely in these launch options; edit them in Steam Properties > Launch Options",
      ),
    ).toBeTruthy();
    expect(toggleFor("Delta").disabled).toBe(true);
  });

  test("keeps MangoHud in place and explains that MAKO manages it", async () => {
    render(<LaunchOptionGamesModal rendererInstalled />);
    await screen.findByText("Epsilon");

    expect(
      screen.getByText(
        "With MAKO, MangoHud and vkBasalt from these launch options stay off. Use Enable MangoHud or Shaders in this game's MAKO profile.",
      ),
    ).toBeTruthy();
    fireEvent.click(toggleFor("Epsilon"));
    expect(setLaunchOptions).toHaveBeenCalledWith(50, `mangohud ${MAKO}`);
  });

  test("searches by name", async () => {
    render(<LaunchOptionGamesModal rendererInstalled />);
    await screen.findByText("Gamma");

    fireEvent.change(screen.getByPlaceholderText("Search for a game"), {
      target: { value: "  GAMM " },
    });
    expect(screen.getByText("Installed Games (1)")).toBeTruthy();
    expect(screen.queryByText("Alpha")).toBeNull();
    fireEvent.click(toggleFor("Gamma"));
    expect(setLaunchOptions).toHaveBeenCalledWith(30, `PROTON_LOG=1 ${MAKO}`);

    fireEvent.change(screen.getByPlaceholderText("Search for a game"), {
      target: { value: "zelda" },
    });
    expect(screen.getByText('No games match "zelda"')).toBeTruthy();
  });

  test("explains the manual path when Steam lists no games", async () => {
    delete globals.collectionStore;
    render(<LaunchOptionGamesModal rendererInstalled />);

    expect(await screen.findByText("No installed games found")).toBeTruthy();
    expect(
      screen.getByText(
        "Copy the launch option and add it under Steam Properties > Launch Options instead.",
      ),
    ).toBeTruthy();
  });
});
