import t from "../i18n/i18n";

// Real frames in MAKO's accent blue and generated frames in purple, the colours the configuration app's split uses.
export const PARTITIONED_REAL_COLOR = "#83bff0";
export const PARTITIONED_GENERATED_COLOR = "#a98bd8";

interface PartitionedSplitBarProps {
  real: number;
  generated: number;
  multiplier: number;
  refresh: number;
  paused: boolean;
}

// Partitioned's split at one refresh rate: a bar sized by real and generated FPS against the refresh rate, with each
// count at its end and the active multiplier between them.
export function PartitionedSplitBar({
  real,
  generated,
  multiplier,
  refresh,
  paused,
}: PartitionedSplitBarProps) {
  return (
    <div data-mako-partitioned-split="true" style={{ paddingTop: "6px" }}>
      <div
        style={{
          display: "flex",
          height: "8px",
          borderRadius: "4px",
          overflow: "hidden",
          background: "rgba(255, 255, 255, 0.12)",
        }}
      >
        <div
          style={{
            flex: paused ? 1 : real,
            background: PARTITIONED_REAL_COLOR,
          }}
        />
        {!paused && generated > 0 && (
          <div
            style={{ flex: generated, background: PARTITIONED_GENERATED_COLOR }}
          />
        )}
        {!paused && real + generated < refresh && (
          <div style={{ flex: refresh - real - generated }} />
        )}
      </div>
      <div
        style={{
          display: "flex",
          justifyContent: "space-between",
          gap: "8px",
          paddingTop: "4px",
          fontSize: "12px",
        }}
      >
        {paused ? (
          <span style={{ color: PARTITIONED_REAL_COLOR }}>
            {t("PARTITIONED_SPLIT_PAUSED", "Generation paused")}
          </span>
        ) : (
          <>
            <span style={{ color: PARTITIONED_REAL_COLOR }}>
              {t("PARTITIONED_SPLIT_REAL", "{real} real", { real })}
            </span>
            <span style={{ color: "#c8dce8" }}>
              {t("PARTITIONED_SPLIT_MULTIPLIER", "up to {multiplier}x at {refresh} Hz", {
                multiplier,
                refresh,
              })}
            </span>
            <span style={{ color: PARTITIONED_GENERATED_COLOR }}>
              {t("PARTITIONED_SPLIT_GENERATED", "{generated} generated", {
                generated,
              })}
            </span>
          </>
        )}
      </div>
    </div>
  );
}
