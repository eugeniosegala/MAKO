import * as DeckyUI from "@decky/ui";
import { detectedRefreshHz } from "../config/frameGenerationType";

interface SteamDisplay {
  is_primary?: boolean;
  is_enabled?: boolean;
  current_mode_id?: number;
  modes?: { id: number; refresh_hz: number }[];
}

interface DisplayStore {
  GetState(): Promise<{ displays?: SteamDisplay[] } | null>;
}

interface GamescopeState {
  is_service_available?: boolean;
  is_app_refresh_rate_supported?: boolean;
}

interface GamescopeService {
  GetState(request: object): Promise<{
    BSuccess(): boolean;
    Body(): { toObject(): { state?: GamescopeState } };
  }>;
}

interface SteamDisplayWindow {
  SystemDisplayManagerStore?: DisplayStore;
  settingsStore?: {
    clientSettings?: {
      gamescope_enable_app_target_framerate?: boolean;
      gamescope_disable_framelimit?: boolean;
      gamescope_app_target_framerate?: number;
    };
  };
  SteamClient?: {
    Settings?: {
      RegisterForSettingsArrayChanges?: (changed: () => void) => {
        unregister(): void;
      };
    };
    System?: {
      DisplayManager?: {
        GetState?: () => unknown;
        RegisterForStateChanges?: (changed: () => void) => {
          unregister(): void;
        };
      };
    };
  };
}

// Decky Loader 4 can also find Steam services that stay private to a module.
// Decky Loader 3 and the pinned @decky/ui types only expose findModuleExport.
function findSteamValue(
  matches: Parameters<typeof DeckyUI.findModuleExport>[0],
): unknown {
  const exported = DeckyUI.findModuleExport(matches);
  if (exported != null) return exported;
  return "findVar" in DeckyUI && typeof DeckyUI.findVar === "function"
    ? DeckyUI.findVar(matches)
    : undefined;
}

// Steam retains the slider value when the limiter is disabled, and can
// retain the Gamescope settings in Desktop Mode. Only use the same target
// as the active Steam frame-limit control. Zero is an explicit "off".
function steamFrameLimitSetting(): number | null {
  const settings = (globalThis as SteamDisplayWindow).settingsStore?.clientSettings;
  if (settings?.gamescope_enable_app_target_framerate !== true) return null;
  if (settings.gamescope_disable_framelimit === true) return 0;
  const fps = settings.gamescope_app_target_framerate;
  return fps != null && Number.isInteger(fps) && fps > 0 && fps <= 1000
    ? fps
    : null;
}

// Quick Access and the running-game relay must see the same reading, even
// when Steam misses a notification. Keep one listener until both detach.
type LimitListener = (fps: number | null, renewal: boolean) => void;
const limitListeners = new Set<LimitListener>();
let limitWatch: ReturnType<typeof createLimitWatch> | undefined;

function createLimitWatch() {
  const steam = globalThis as SteamDisplayWindow;
  let active = true;
  let verified = false;
  let pending: symbol | undefined;
  let retries = 2;
  let registration: { unregister(): void } | undefined;

  const read = (renewal = false) => {
    if (!active) return;
    const fps = steamFrameLimitSetting();
    for (const listener of limitListeners) listener(fps, renewal);
  };

  const subscribe = async (request: symbol) => {
    if (!steam.settingsStore?.clientSettings) return;
    const service = findSteamValue(
      (value) =>
        value?.GetStateHandler?.name === "Gamescope.GetState#1" &&
        typeof value.GetState === "function",
    ) as GamescopeService | undefined;
    const reply = await service?.GetState({});
    if (!active || request !== pending || !reply?.BSuccess()) return;
    const state = reply.Body().toObject().state;
    if (!state) return;
    if (!state.is_service_available || !state.is_app_refresh_rate_supported) {
      retries = 0;
      return;
    }
    verified = true;
    read();
    // Let Steam finish applying the settings delta to its own store first.
    registration =
      steam.SteamClient?.Settings?.RegisterForSettingsArrayChanges?.(() =>
        queueMicrotask(read),
      );
  };
  return {
    refresh(renewal: boolean) {
      if (verified) return read(renewal);
      // Share an in-flight query when the panel opens. Only the relay's
      // next two five-second checks may supersede a stalled query.
      if (renewal) {
        if (!retries) return;
        --retries;
      } else if (pending) return;
      const request = Symbol();
      pending = request;
      void subscribe(request)
        .catch(() => {
          // A failed registration still leaves the verified reading usable.
        })
        .finally(() => {
          if (request === pending) pending = undefined;
        });
    },
    stop() {
      active = false;
      registration?.unregister?.();
    },
  };
}

export function watchSteamFrameLimit(onChange: LimitListener) {
  limitListeners.add(onChange);
  limitWatch ??= createLimitWatch();
  limitWatch.refresh(false);
  return () => {
    limitListeners.delete(onChange);
    if (limitListeners.size === 0) {
      limitWatch?.stop();
      limitWatch = undefined;
    }
  };
}

export function refreshSteamFrameLimit() {
  limitWatch?.refresh(true);
}

// Steam's store decodes the native display manager reply. It is created lazily
// on clients that have not opened display settings yet.
function displayStore(steam: SteamDisplayWindow): DisplayStore | undefined {
  if (steam.SystemDisplayManagerStore) return steam.SystemDisplayManagerStore;
  if (!steam.SteamClient?.System?.DisplayManager?.GetState) return;
  const store = findSteamValue(
    (value) =>
      typeof value?.Get === "function" &&
      typeof value.prototype?.GetState === "function" &&
      typeof value.prototype?.ClearModeOverride === "function",
  ) as { Get(): DisplayStore } | undefined;
  return store?.Get();
}

async function currentRefreshHz(
  steam: SteamDisplayWindow,
): Promise<number | null | undefined> {
  try {
    // Only a missing store warrants another lookup. An unknown mode is a
    // completed reading and should wait for a display change.
    const store = displayStore(steam);
    if (!store) return undefined;
    const state = await store.GetState();
    const displays = state?.displays;
    // A docked Deck can still list the internal panel. Match the active
    // mode of the primary output, never a supported maximum or an FPS cap.
    const display =
      displays?.find((d) => d.is_primary === true && d.is_enabled !== false) ??
      displays?.find((d) => d.is_enabled === true);
    if (!display || !Number.isInteger(display.current_mode_id)) return null;
    const mode = display.modes?.find((m) => m.id === display.current_mode_id);
    return detectedRefreshHz(mode?.refresh_hz);
  } catch {
    return null;
  }
}

export function watchSteamDisplayRefresh(
  onChange: (hz: number | null) => void,
) {
  const steam = globalThis as SteamDisplayWindow;
  let active = true;
  let revision = 0;
  let retries = 2;
  let retry: ReturnType<typeof setTimeout> | undefined;
  let registration: { unregister(): void } | undefined;
  const refresh = async () => {
    if (!active) return;
    clearTimeout(retry);
    const request = ++revision;
    const hz = await currentRefreshHz(steam);
    if (!active || revision !== request) return;
    if (hz === undefined && retries > 0) {
      --retries;
      retry = setTimeout(start, 1000);
    }
    onChange(hz ?? null);
  };
  function start() {
    try {
      registration ??=
        steam.SteamClient?.System?.DisplayManager?.RegisterForStateChanges?.(
          refresh,
        );
    } catch {
      // The initial reading still works without change notifications.
    }
    void refresh();
  }
  start();
  return () => {
    active = false;
    clearTimeout(retry);
    registration?.unregister?.();
  };
}
