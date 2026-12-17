import { Router } from "@decky/ui";
import { setSteamFrameLimit } from "../api/makoApi";
import {
  refreshSteamFrameLimit,
  watchSteamFrameLimit,
} from "../api/steamDisplay";

function runningAppId(): number {
  const id = Number(Router?.MainRunningApp?.appid);
  return Number.isInteger(id) && id > 0 && id <= 0xffffffff && id !== 769 ? id : 0;
}

// Quick Access unmounts the editor. Keep the running game's limit live for
// the plugin lifetime, including when Steam changes it outside the panel.
export function registerSteamFrameLimit(): () => void {
  let appId = 0;
  let unsubscribe: (() => void) | undefined;
  let lastFps: number | null = null;
  let sending = false;
  let latest: [number, number | null] | undefined;

  async function publish(id: number, fps: number | null) {
    // Keep at most one pending update during a slider drag or a slow RPC.
    lastFps = fps;
    latest = [id, fps];
    if (sending) return;
    sending = true;
    while (latest) {
      const args = latest;
      latest = undefined;
      try {
        await setSteamFrameLimit(...args);
      } catch {
        // A backend restart loses the lock. The next refresh republishes.
      }
    }
    sending = false;
  }

  function detach() {
    unsubscribe?.();
    unsubscribe = undefined;
    if (lastFps !== null) void publish(appId, null);
  }

  function refresh() {
    const running = runningAppId();
    if (running !== appId) {
      detach();
      appId = running;
      if (!appId) return;
      unsubscribe = watchSteamFrameLimit((fps, renewal) => {
        if (fps === lastFps && (!renewal || fps === null)) return;
        if (runningAppId() === appId) void publish(appId, fps);
      });
    } else {
      // The preview can be the only listener while Steam is still starting.
      // With no listener this does no lookup and publishes nothing.
      refreshSteamFrameLimit();
    }
  }

  refresh();
  const timer = setInterval(refresh, 5000);
  return () => {
    clearInterval(timer);
    detach();
  };
}
