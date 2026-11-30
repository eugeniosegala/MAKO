import { useEffect, useRef, useState } from "react";
import { ButtonItem, PanelSectionRow } from "@decky/ui";
import {
  getRemotePlayStatus,
  installRemotePlayOverride,
  removeRemotePlayOverride,
  type RemotePlayResult,
} from "../api/makoApi";
import t from "../i18n/i18n";
import { MakoInfo } from "./MakoInfo";
import {
  MakoSectionHeader,
  MakoSectionTail,
  makoAccentColor,
  makoPanelDivider,
  makoPanelStyle,
} from "./MakoUi";

interface RemotePlaySectionProps {
  onPrepare?: () => Promise<void>;
  onChanged?: () => void;
  // The status the panel last showed, displayed until the first poll answers
  // and dropped if that poll fails; the action always waits for a live status.
  restoredStatus?: RemotePlayResult | null;
  // null drops a restored status whose first live read failed.
  onStatus?: (status: RemotePlayResult | null) => void;
}

export function RemotePlaySection({
  onPrepare,
  onChanged,
  restoredStatus,
  onStatus,
}: RemotePlaySectionProps) {
  const [status, setStatus] = useState<RemotePlayResult>();
  const [restoredDropped, setRestoredDropped] = useState(false);
  const shownStatus =
    status ?? (restoredDropped ? undefined : restoredStatus) ?? undefined;
  const statusVerified = useRef(false);
  const onStatusRef = useRef(onStatus);
  onStatusRef.current = onStatus;
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState("");
  const busyRef = useRef(false);
  const generation = useRef(0);
  const mounted = useRef(true);

  useEffect(() => {
    mounted.current = true;
    let inFlight = false;
    const poll = async () => {
      if (inFlight || busyRef.current) return;
      inFlight = true;
      const request = ++generation.current;
      try {
        const result = await getRemotePlayStatus();
        if (
          mounted.current &&
          request === generation.current &&
          !busyRef.current
        ) {
          statusVerified.current = true;
          setStatus(result);
          setError(result.error || "");
          onStatusRef.current?.(result);
        }
      } catch (failure) {
        if (mounted.current && request === generation.current) {
          setError(String(failure));
          if (!statusVerified.current) {
            setRestoredDropped(true);
            onStatusRef.current?.(null);
          }
        }
      } finally {
        inFlight = false;
      }
    };
    void poll();
    const timer = setInterval(() => void poll(), 2000);
    return () => {
      mounted.current = false;
      ++generation.current;
      clearInterval(timer);
    };
  }, []);

  const act = async (remove: boolean) => {
    if (busyRef.current || !status) return;
    busyRef.current = true;
    ++generation.current;
    setBusy(true);
    setError("");
    try {
      await onPrepare?.();
      // Enabling again after a Steam update reapplies the override.
      const result = await (remove
        ? removeRemotePlayOverride()
        : installRemotePlayOverride());
      if (mounted.current) {
        setStatus(result);
        setError(result.error || "");
        onStatusRef.current?.(result);
        if (result.success) onChanged?.();
      }
    } catch (failure) {
      if (mounted.current) setError(String(failure));
    } finally {
      busyRef.current = false;
      if (mounted.current) setBusy(false);
    }
  };

  const notice = busy
    ? ""
    : error ||
      (shownStatus?.steam_updated
        ? t(
            "REMOTE_PLAY_STEAM_UPDATED",
            "Steam updated its streaming client. Close any streams, then reapply the override.",
          )
        : shownStatus?.message) ||
      "";
  const removes = Boolean(shownStatus?.managed && !shownStatus.steam_updated);
  const attention = Boolean(
    notice || shownStatus?.conflict || shownStatus?.success === false,
  );
  const state = busy
    ? "working"
    : attention
      ? "attention"
      : !shownStatus
        ? "checking"
        : shownStatus.frame_generation_active
          ? "active"
          : shownStatus.running
            ? "streaming"
            : shownStatus.installed
              ? "ready"
              : !shownStatus.available
                ? "unavailable"
                : "disabled";
  const statusText =
    state === "working"
      ? t("REMOTE_PLAY_WORKING", "Working…")
      : state === "attention"
        ? t("REMOTE_PLAY_ATTENTION", "Needs attention")
        : state === "checking"
          ? t("REMOTE_PLAY_CHECKING", "Checking Remote Play…")
          : state === "active"
            ? t("REMOTE_PLAY_ACTIVE", "Remote Play — frame generation active")
            : state === "streaming"
              ? t(
                  "REMOTE_PLAY_RUNNING",
                  "Remote Play running — frame generation inactive",
                )
              : state === "ready"
                ? t(
                    "REMOTE_PLAY_READY",
                    "Override installed — waiting for a stream",
                  )
                : state === "unavailable"
                  ? t(
                      "REMOTE_PLAY_UNAVAILABLE",
                      "Native Steam streaming client unavailable",
                    )
                  : t("REMOTE_PLAY_OFF", "Remote Play override not installed");
  const indicatorColor =
    state === "attention" || state === "unavailable"
      ? "#f4a259"
      : state === "active"
        ? "#5fe3b1"
        : state === "disabled"
          ? "#738891"
          : makoAccentColor;

  return (
    <>
      <MakoSectionHeader>
        {t("REMOTE_PLAY_TITLE", "Remote Play")}
      </MakoSectionHeader>
      <PanelSectionRow>
        <MakoSectionTail>
          <div
            style={{
              width: "100%",
              display: "grid",
              gap: "12px",
              marginTop: "8px",
            }}
          >
            <div
              className={`Mako_BrandButton${removes ? " Mako_BrandButton--danger" : ""}`}
              style={{ width: "100%" }}
            >
              <ButtonItem
                layout="below"
                bottomSeparator="none"
                description={
                  <MakoInfo
                    className="Mako_OptionDescription"
                    style={{
                      color: "#aebfc5",
                      fontSize: "10px",
                      fontWeight: 400,
                      lineHeight: 1.4,
                    }}
                  >
                    {t(
                      "REMOTE_PLAY_DESCRIPTION",
                      "Uses the selected profile for native Steam streams. Select a profile before starting a stream. Replaces Steam’s streaming client with a wrapper and preserves the original for removal. Close streams before changing it; Steam updates may require reinstalling the override. Steam Link and browser streaming are not supported.",
                    )}
                  </MakoInfo>
                }
                onClick={() => void act(removes)}
                disabled={
                  !status?.success ||
                  busy ||
                  status.running ||
                  (!status.managed && (!status.available || status.conflict))
                }
              >
                {busy
                  ? t("REMOTE_PLAY_WORKING", "Working…")
                  : shownStatus?.steam_updated
                    ? t("REMOTE_PLAY_REAPPLY", "Reapply Remote Play Override")
                    : removes
                      ? t("REMOTE_PLAY_REMOVE", "Remove Remote Play Override")
                      : t("REMOTE_PLAY_INSTALL", "Override Remote Play")}
              </ButtonItem>
            </div>
            {shownStatus?.steam_updated && (
              // Removal stays available if reapplying cannot succeed.
              <div
                className="Mako_BrandButton Mako_BrandButton--danger"
                style={{ width: "100%" }}
              >
                <ButtonItem
                  layout="below"
                  bottomSeparator="none"
                  onClick={() => void act(true)}
                  disabled={!status?.success || busy || status.running}
                >
                  {t("REMOTE_PLAY_REMOVE", "Remove Remote Play Override")}
                </ButtonItem>
              </div>
            )}
            <div
              data-mako-remote-play-status={state}
              style={{ ...makoPanelStyle, width: "100%" }}
            >
              <div
                role="status"
                aria-live="polite"
                aria-atomic="true"
                style={{
                  display: "grid",
                  gridTemplateColumns: "8px minmax(0, 1fr)",
                  gap: "8px",
                  padding: "10px 12px",
                  alignItems: "center",
                }}
              >
                <span
                  aria-hidden="true"
                  style={{
                    width: "7px",
                    height: "7px",
                    borderRadius: "50%",
                    background: indicatorColor,
                  }}
                />
                <div style={{ minWidth: 0 }}>
                  <div
                    style={{
                      color: "#839da5",
                      fontSize: "9px",
                      fontWeight: 500,
                      lineHeight: 1.3,
                      marginBottom: "3px",
                    }}
                  >
                    {t("REMOTE_PLAY_STATUS", "Status")}
                  </div>
                  <div
                    style={{
                      color: "#d7e7eb",
                      fontSize: "10px",
                      fontWeight: 500,
                      lineHeight: 1.4,
                      overflowWrap: "anywhere",
                    }}
                  >
                    {statusText}
                  </div>
                </div>
              </div>
              {notice && (
                <div
                  role="alert"
                  style={{
                    borderTop: makoPanelDivider,
                    padding: "8px 12px",
                    color: "#f7d9b4",
                    fontSize: "10px",
                    fontWeight: 400,
                    lineHeight: 1.4,
                    overflowWrap: "anywhere",
                  }}
                >
                  {notice}
                </div>
              )}
            </div>
          </div>
        </MakoSectionTail>
      </PanelSectionRow>
    </>
  );
}
