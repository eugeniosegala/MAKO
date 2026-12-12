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

interface SteamDisplayWindow {
  SystemDisplayManagerStore?: DisplayStore;
  SteamClient?: {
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
