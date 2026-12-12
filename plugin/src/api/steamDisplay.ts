import { findModuleExport } from "@decky/ui";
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

// Steam retains the slider value when the limiter is disabled, and can
// retain the Gamescope settings in Desktop Mode. Only use the same target
// as the active Steam frame-limit control. Zero is an explicit "off".
export function watchSteamFrameLimit(onChange: (fps: number | null) => void) {
  const steam = globalThis as SteamDisplayWindow;
  let active = true;
  let registration: { unregister(): void } | undefined;

  const read = () => {
    if (!active) return;
    const settings = steam.settingsStore?.clientSettings;
    const fps = settings?.gamescope_app_target_framerate;
    if (settings?.gamescope_enable_app_target_framerate !== true) {
      onChange(null);
    } else if (settings.gamescope_disable_framelimit === true) {
      onChange(0);
    } else {
      onChange(
        fps != null && Number.isInteger(fps) && fps > 0 && fps <= 1000
          ? fps
          : null,
      );
    }
  };

  const subscribe = async () => {
    if (!steam.settingsStore?.clientSettings) return;
    const service = findModuleExport(
      (value) =>
        value?.GetStateHandler?.name === "Gamescope.GetState#1" &&
        typeof value.GetState === "function",
    ) as GamescopeService | undefined;
    const reply = await service?.GetState({});
    if (!active || !reply?.BSuccess()) return;
    const state = reply.Body().toObject().state;
    if (!state?.is_service_available || !state.is_app_refresh_rate_supported)
      return;
    read();
    // Let Steam finish applying the settings delta to its own store first.
    registration =
      steam.SteamClient?.Settings?.RegisterForSettingsArrayChanges?.(() =>
        queueMicrotask(read),
      );
  };
  void subscribe().catch(() => {
    // Keep Renderer feedback if Gamescope is unavailable, or the initial
    // Steam reading if only the notification registration failed.
  });
  return () => {
    active = false;
    registration?.unregister?.();
  };
}

// Steam's store decodes the native display manager reply. It is created lazily
// on clients that have not opened display settings yet.
function displayStore(steam: SteamDisplayWindow): DisplayStore | undefined {
  if (steam.SystemDisplayManagerStore) return steam.SystemDisplayManagerStore;
  if (!steam.SteamClient?.System?.DisplayManager?.GetState) return;
  const store = findModuleExport(
    (value) =>
      typeof value?.Get === "function" &&
      typeof value.prototype?.GetState === "function" &&
      typeof value.prototype?.ClearModeOverride === "function",
  ) as { Get(): DisplayStore } | undefined;
  return store?.Get();
}

async function currentRefreshHz(
  steam: SteamDisplayWindow,
): Promise<number | null> {
  try {
    const state = await displayStore(steam)?.GetState();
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
  const refresh = async () => {
    if (!active) return;
    const request = ++revision;
    const hz = await currentRefreshHz(steam);
    if (active && revision === request) onChange(hz);
  };
  let registration: { unregister(): void } | undefined;
  try {
    registration =
      steam.SteamClient?.System?.DisplayManager?.RegisterForStateChanges?.(
        refresh,
      );
  } catch {
    // The initial reading still works without change notifications.
  }
  void refresh();
  return () => {
    active = false;
    registration?.unregister?.();
  };
}
