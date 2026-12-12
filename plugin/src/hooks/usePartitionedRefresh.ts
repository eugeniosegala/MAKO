import { useEffect, useState } from "react";
import { watchSteamDisplayRefresh } from "../api/steamDisplay";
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
