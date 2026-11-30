import { useCallback, useEffect, useRef, useState } from "react";
import {
  getMakoFgShaderStatus,
  prepareMakoFgShaders,
  type MakoFgShaderStatusResult,
} from "../api/makoApi";
import {
  MAKO_FG_SHADER_IDLE_POLL_INTERVAL_MS,
  MAKO_FG_SHADER_PREPARING_POLL_INTERVAL_MS,
  MAKO_FG_SHADER_REQUEST_POLL_MS,
} from "../config/uiTiming";

export interface MakoFgShaderStatus {
  /** Null until the first answer, and when an older backend has no status. */
  status: MakoFgShaderStatusResult | null;
  /** Whether a preparation was just requested and has not reported yet. */
  requested: boolean;
  /** Start a preparation now, after a failed or interrupted one. */
  prepare: () => Promise<void>;
}

/**
 * The shared MAKO FG shader cache preparation while the panel shows an
 * installed Renderer. Polls quickly during a preparation and for a few seconds
 * after one is requested, and slowly otherwise, because MAKO Decky starts one
 * after installation and at startup.
 */
export function useMakoFgShaderStatus(enabled: boolean): MakoFgShaderStatus {
  const [status, setStatus] = useState<MakoFgShaderStatusResult | null>(null);
  const [requested, setRequested] = useState(false);
  const [generation, setGeneration] = useState(0);
  const requestedUntil = useRef(0);

  useEffect(() => {
    if (!enabled) {
      setStatus(null);
      return;
    }
    let active = true;
    let timer: ReturnType<typeof setTimeout>;
    const refresh = async () => {
      let next: MakoFgShaderStatusResult | null = null;
      try {
        const result = await getMakoFgShaderStatus();
        next = result?.success ? result : null;
      } catch {
        next = null;
      }
      if (!active) return;
      setStatus(next);
      const waiting = Date.now() < requestedUntil.current;
      if (next?.state === "preparing" || !waiting) setRequested(false);
      timer = setTimeout(
        refresh,
        next?.state === "preparing" || waiting
          ? MAKO_FG_SHADER_PREPARING_POLL_INTERVAL_MS
          : MAKO_FG_SHADER_IDLE_POLL_INTERVAL_MS,
      );
    };
    void refresh();
    return () => {
      active = false;
      clearTimeout(timer);
    };
  }, [enabled, generation]);

  const prepare = useCallback(async () => {
    let started = false;
    try {
      started = (await prepareMakoFgShaders())?.success === true;
    } catch {
      started = false;
    }
    requestedUntil.current = started ? Date.now() + MAKO_FG_SHADER_REQUEST_POLL_MS : 0;
    setRequested(started);
    setGeneration((value) => value + 1);
  }, []);

  return { status, requested, prepare };
}
