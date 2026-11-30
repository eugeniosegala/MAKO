import { PanelSectionRow } from "@decky/ui";
import type { ModelStatusResult } from "../api/makoApi";
import { MakoInlineTip } from "./MakoUi";
import t from "../i18n/i18n";

export interface ModelWarningProps {
  ls1?: ModelStatusResult | null;
  lsfg?: ModelStatusResult | null;
  dllMissing?: boolean;
  lsfgIncompatible?: boolean;
  ls1Incompatible?: boolean;
}

const dllUnavailable = (status?: ModelStatusResult | null) =>
  status?.compatible === false && status.reason === "dll-unavailable";
const unverified = (status?: ModelStatusResult | null) =>
  status?.compatible == null && status?.reason === "inspection-unavailable";

/** Explain unavailable Lossless Scaling choices, including with info hidden. */
export function ModelWarning({
  ls1,
  lsfg,
  dllMissing = false,
  lsfgIncompatible = false,
  ls1Incompatible = false,
}: ModelWarningProps) {
  const missingDll = dllMissing || dllUnavailable(ls1) || dllUnavailable(lsfg);
  const hasWarning = missingDll || lsfgIncompatible || ls1Incompatible;
  const inspectionUnavailable =
    !missingDll && (unverified(ls1) || unverified(lsfg));
  if (!hasWarning && !inspectionUnavailable) return null;

  return (
    <PanelSectionRow>
      <div
        role={hasWarning ? "alert" : "status"}
        style={{ marginBottom: "6px" }}
      >
        <MakoInlineTip tone={hasWarning ? "warning" : "info"} alwaysVisible>
          <div style={{ fontWeight: 700 }}>
            {t("MODEL_WARNING_TITLE", "Lossless Scaling (optional)")}
          </div>
          <ul
            style={{
              margin: "4px 0 0",
              paddingLeft: "16px",
              display: "grid",
              gap: "3px",
            }}
          >
            {missingDll && (
              <li>
                {t(
                  "LOSSLESS_WARNING_REQUIRED",
                  "Lossless Scaling unavailable. Unavailable models switch to MAKO automatically. FG model changes need a game restart; Shaders remain available.",
                )}
              </li>
            )}
            {!missingDll && lsfgIncompatible && (
              <li>
                {t(
                  "MODEL_WARNING_LSFG_INCOMPATIBLE",
                  "LSFG failed the compatibility check. Affected selections switch to MAKO FG.",
                )}
              </li>
            )}
            {!missingDll && ls1Incompatible && (
              <li>
                {t(
                  "MODEL_WARNING_LS1_INCOMPATIBLE",
                  "LS1 failed the compatibility check. Affected selections switch to MAKO Scaler.",
                )}
              </li>
            )}
            {inspectionUnavailable && (
              <li>
                {t(
                  "MODEL_WARNING_INSPECTION_UNAVAILABLE",
                  "Lossless Scaling compatibility could not be fully verified. Unverified selections are unchanged.",
                )}
              </li>
            )}
          </ul>
        </MakoInlineTip>
      </div>
    </PanelSectionRow>
  );
}
