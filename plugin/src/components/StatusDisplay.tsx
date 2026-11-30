import { ButtonItem, PanelSectionRow } from "@decky/ui";
import { FiAlertCircle, FiCheckCircle, FiXCircle } from "react-icons/fi";
import t from "../i18n/i18n";
import type { MakoFgShaderStatusResult } from "../api/makoApi";
import { useMakoFgShaderStatus } from "../hooks/useMakoFgShaderStatus";

interface StatusDisplayProps {
  dllDetected: boolean;
  isInstalled: boolean;
  installationStatus: string;
  /** The installed Renderer differs from MAKO Decky's; updating it prepares the shaders. */
  engineUpdateRequired?: boolean;
  topMargin?: string;
}

interface StatusRowProps {
  state: "ready" | "checking" | "missing";
  text: string;
  /** A second, smaller line, such as why a preparation failed. */
  detail?: string;
  separated?: boolean;
}

/** Long failure reasons stay readable in the panel; the full text is in the logs. */
const DETAIL_LIMIT = 160;

/**
 * A failed or missing preparation can be started again from the panel. Not
 * while a Renderer update is pending: an older installed Renderer may lack the
 * command, and updating starts a preparation anyway.
 */
export function canPrepareMakoFgShaders(
  status: MakoFgShaderStatusResult | null,
  requested: boolean,
  engineUpdateRequired = false,
): boolean {
  return !requested && !engineUpdateRequired
    && (status?.state === "failed" || status?.state === "not-prepared");
}

/**
 * The row for MAKO FG's shared shader cache. MAKO Decky prepares it after
 * installation and at startup; an unprepared cache compiles at the next game
 * launch instead. No row without an answer or without MAKO FG.
 */
export function makoFgShaderRow(
  status: MakoFgShaderStatusResult | null,
  requested = false,
): StatusRowProps | null {
  if (requested && status && status.state !== "preparing" && status.state !== "unavailable")
    return {
      state: "checking",
      text: t("STATUS_MAKO_FG_SHADERS_STARTING", "Preparing MAKO FG shaders…"),
    };
  switch (status?.state) {
    case "ready":
      return {
        state: "ready",
        text: t("STATUS_MAKO_FG_SHADERS_READY", "MAKO FG shaders ready"),
      };
    case "preparing":
      return {
        state: "checking",
        text: t(
          "STATUS_MAKO_FG_SHADERS_PREPARING",
          "Preparing MAKO FG shaders ({completed} of {total})",
          { completed: status.completed_steps, total: status.total_steps },
        ),
      };
    case "not-prepared":
      return {
        state: "checking",
        text: t(
          "STATUS_MAKO_FG_SHADERS_NOT_PREPARED",
          "MAKO FG shaders compile at the next game launch",
        ),
      };
    case "failed": {
      const reason = status.error?.trim() ?? "";
      return {
        state: "missing",
        text: t(
          "STATUS_MAKO_FG_SHADERS_FAILED",
          "MAKO FG shaders could not be prepared",
        ),
        ...(reason && {
          detail: reason.length > DETAIL_LIMIT ? `${reason.slice(0, DETAIL_LIMIT - 1)}…` : reason,
        }),
      };
    }
    default:
      return null;
  }
}

function StatusRow({ state, text, detail, separated = false }: StatusRowProps) {
  const accent = state === "ready" ? "#65b9c9" : "#c89558";
  const Icon = state === "ready" ? FiCheckCircle : state === "missing" ? FiXCircle : FiAlertCircle;

  return (
    <div
      style={{
        minHeight: "38px",
        padding: "7px 10px",
        boxSizing: "border-box",
        display: "flex",
        alignItems: "center",
        gap: "9px",
        borderTop: separated ? "1px solid rgba(77, 170, 190, 0.16)" : "none",
        color: "#e6f2f5",
        fontSize: "13px",
        fontWeight: "500",
        lineHeight: "1.3"
      }}
    >
      <Icon
        aria-hidden="true"
        style={{
          width: "16px",
          height: "16px",
          flex: "0 0 16px",
          color: accent
        }}
      />
      <span>
        {text}
        {detail && (
          <span
            style={{
              display: "block",
              marginTop: "2px",
              color: "#a9c4cb",
              fontSize: "11px",
              fontWeight: "400",
              wordBreak: "break-word"
            }}
          >
            {detail}
          </span>
        )}
      </span>
    </div>
  );
}

export function StatusDisplay({
  dllDetected,
  isInstalled,
  installationStatus,
  engineUpdateRequired = false,
  topMargin = "0"
}: StatusDisplayProps) {
  // Keep essential labels visible even when status text is empty during refresh.
  // Preserve supplied progress and error messages.
  const rendererText = installationStatus?.trim()
    ? installationStatus
    : isInstalled
      ? t("STATUS_ENGINE_INSTALLED", "MAKO Renderer installed")
      : t("STATUS_ENGINE_CHECKING", "Checking MAKO Renderer…");
  const shaders = useMakoFgShaderStatus(isInstalled);
  const shaderRow = makoFgShaderRow(shaders.status, shaders.requested);

  return (
    <>
    <PanelSectionRow>
      <div
        style={{
          marginTop: topMargin,
          marginBottom: "0",
          width: "100%",
          boxSizing: "border-box",
          overflow: "hidden",
          background: "linear-gradient(135deg, rgba(7, 31, 49, 0.72), rgba(8, 55, 68, 0.46))",
          border: "1px solid rgba(77, 170, 190, 0.28)",
          borderRadius: "6px",
          boxShadow: "inset 0 1px 0 rgba(255, 255, 255, 0.035), 0 2px 5px rgba(0, 0, 0, 0.16)"
        }}
      >
        <StatusRow state={isInstalled ? "ready" : "checking"} text={rendererText} />
        {shaderRow && <StatusRow {...shaderRow} separated />}
        <StatusRow
          state={dllDetected ? "ready" : "missing"}
          text={dllDetected
            ? t("STATUS_LOSSLESS_INSTALLED", "Lossless Scaling installed (optional)")
            : t("STATUS_LOSSLESS_NOT_INSTALLED", "Lossless Scaling not installed (optional)")}
          separated
        />
      </div>
    </PanelSectionRow>
    {canPrepareMakoFgShaders(shaders.status, shaders.requested, engineUpdateRequired) && (
      <PanelSectionRow>
        <ButtonItem layout="below" onClick={() => void shaders.prepare()}>
          {t("STATUS_MAKO_FG_SHADERS_PREPARE", "Prepare MAKO FG shaders")}
        </ButtonItem>
      </PanelSectionRow>
    )}
    </>
  );
}
