import { useEffect, useState } from "react";
import {
  watchSteamDisplayRefresh,
  watchSteamFrameLimit,
} from "../api/steamDisplay";
import { detectedRefreshHz } from "../config/frameGenerationType";

// Steam describes the panel's display. The game can be on another output,
// so its Renderer always takes precedence once it reports a rate.
export function usePartitionedRefresh(
  rendererHz: number | null,
  enabled: boolean,
) {
  const reported = detectedRefreshHz(rendererHz);
  const [steamHz, setSteamHz] = useState<number | null>(null);
  const needsSteam = enabled && reported === null;
  useEffect(() => {
    if (!needsSteam) {
      setSteamHz(null);
      return;
    }
    return watchSteamDisplayRefresh(setSteamHz);
  }, [needsSteam]);
  return reported ?? steamHz;
}

// The Renderer can retain the last gameplay measurement while Quick Access
// has focus. An explicit Steam selection is current even before gameplay
// resumes, and clearing it must discard that old measurement.
export function usePartitionedOutputLimit(
  rendererFps: number | null,
  enabled: boolean,
) {
  const [steamFps, setSteamFps] = useState<number | null>(null);
  useEffect(() => {
    if (!enabled) {
      setSteamFps(null);
      return;
    }
    return watchSteamFrameLimit(setSteamFps);
  }, [enabled]);
  return steamFps ?? rendererFps;
}
