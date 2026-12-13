import type { ModelFamilyWarning } from "../hooks/useModelWarnings";
import { MakoInlineTip } from "./MakoUi";
import t from "../i18n/i18n";

export type ModelFamily = "frame-generation" | "scaling";

function warningMessage(family: ModelFamily, warning: ModelFamilyWarning) {
  const frameGeneration = family === "frame-generation";
  if (warning.missing) {
    return frameGeneration
      ? t(
          "MODEL_WARNING_LSFG_MISSING",
          "Lossless Scaling was not found, so MAKO FG runs instead. Your LSFG choice stays saved for when it is installed.",
        )
      : t(
          "MODEL_WARNING_LS1_MISSING",
          "Lossless Scaling was not found, so MAKO Scaler runs instead. Your LS1 choice stays saved for when it is installed.",
        );
  }
  if (warning.incompatible) {
    return frameGeneration
      ? t(
          "MODEL_WARNING_LSFG_INCOMPATIBLE",
          "LSFG failed the compatibility check; MAKO FG runs instead.",
        )
      : t(
          "MODEL_WARNING_LS1_INCOMPATIBLE",
          "LS1 failed the compatibility check; MAKO Scaler runs instead.",
        );
  }
  if (warning.untested) {
    return frameGeneration
      ? t(
          "MODEL_WARNING_LSFG_UNTESTED",
          "LSFG: this Lossless Scaling version is untested with MAKO and may show glitches.",
        )
      : t(
          "MODEL_WARNING_LS1_UNTESTED",
          "LS1: this Lossless Scaling version is untested with MAKO and may show glitches.",
        );
  }
  if (warning.unverified) {
    return t(
      "MODEL_WARNING_INSPECTION_UNAVAILABLE",
      "Lossless Scaling compatibility could not be fully verified. Unverified selections are unchanged.",
    );
  }
  return null;
}

/**
 * Explain a picker's selected Lossless Scaling model beside the picker, even
 * with info hidden. The choice stays selectable and saved.
 */
export function ModelWarning({
  family,
  warning,
}: {
  family: ModelFamily;
  warning?: ModelFamilyWarning | null;
}) {
  const message = warning ? warningMessage(family, warning) : null;
  if (!warning || !message) return null;
  const isWarning = !warning.unverified;
  return (
    <div
      role={isWarning ? "alert" : "status"}
      data-mako-model-warning={family}
      data-mako-info-keep="true"
    >
      <MakoInlineTip tone={isWarning ? "warning" : "info"} alwaysVisible>
        <div>{message}</div>
        {warning.branchAdvice && (
          <div data-mako-branch-tip="true" style={{ marginTop: "4px" }}>
            {t(
              "MODEL_WARNING_BRANCH_TIP",
              "If Lossless Scaling isn't on its {branch} branch, switch to it: in Steam, open Lossless Scaling's Properties > Betas and select {branch}.",
              { branch: warning.branchAdvice },
            )}
          </div>
        )}
      </MakoInlineTip>
    </div>
  );
}
