import { partitionedSlots } from "../config/frameGenerationType";
import t from "../i18n/i18n";

// Real frames in MAKO's accent blue and generated frames in purple, the colours the configuration app's split uses.
export const PARTITIONED_REAL_COLOR = "#83bff0";
export const PARTITIONED_GENERATED_COLOR = "#a98bd8";
// Each generated slot after a real frame in its own colour, purple to rose, so the bar shows how frames are split.
export const PARTITIONED_SLOT_COLORS = [
  PARTITIONED_GENERATED_COLOR,
  "#c590dd",
  "#dd94c8",
  "#e899a9",
];
const PARTITIONED_UNFILLED_COLOR = "rgba(255, 255, 255, 0.12)";

interface PartitionedSplitBarProps {
  real: number;
  generated: number;
  multiplier: number;
  refresh: number;
  outputLimit?: number | null;
  assumedRefresh: boolean;
  paused: boolean;
  // Below description text the bar needs more room than directly under the slider.
  belowText: boolean;
}

// Partitioned's split at one refresh rate: a bar sized by real and generated FPS against the refresh rate, with the
// generated part in one piece per slot after a real frame, each count at its end and the active multiplier between
// them. It is live state, so it stays when info is hidden.
export function PartitionedSplitBar({
  real,
  generated,
  multiplier,
  refresh,
  outputLimit,
  assumedRefresh,
  paused,
  belowText,
}: PartitionedSplitBarProps) {
  const slots = paused ? [] : partitionedSlots({ real, generated, multiplier });
  return (
    <div
      data-mako-partitioned-split="true"
      data-mako-info-keep="true"
      style={{ paddingTop: belowText ? "10px" : "6px" }}
    >
      <div style={{ display: "flex", gap: "2px", height: "8px" }}>
        <div
          data-mako-partitioned-piece="real"
          style={{
            flex: paused ? 1 : real,
            borderRadius: "4px",
            background: PARTITIONED_REAL_COLOR,
          }}
        />
        {slots.map((count, index) => (
          <div
            key={index}
            data-mako-partitioned-piece={`slot-${index + 1}`}
            style={{
              flex: count,
              borderRadius: "4px",
              background:
                PARTITIONED_SLOT_COLORS[index % PARTITIONED_SLOT_COLORS.length],
            }}
          />
        ))}
        {!paused && real + generated < refresh && (
          <div
            data-mako-partitioned-piece="unfilled"
            style={{
              flex: refresh - real - generated,
              borderRadius: "4px",
              background: PARTITIONED_UNFILLED_COLOR,
            }}
          />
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
            <span style={{ color: PARTITIONED_REAL_COLOR, flexShrink: 0, whiteSpace: "nowrap" }}>
              {t("PARTITIONED_SPLIT_REAL", "{real} real", { real })}
            </span>
            <span
              style={{
                color: "#c8dce8",
                flex: "0 1 auto",
                minWidth: 0,
                textAlign: "center",
              }}
            >
              {outputLimit
                ? t("PARTITIONED_SPLIT_LIMIT", "{refresh} Hz · {limit} FPS limit", {
                    refresh,
                    limit: outputLimit,
                  })
                : assumedRefresh
                ? t("PARTITIONED_SPLIT_FALLBACK", "up to {multiplier}x assuming {refresh} Hz", {
                    multiplier,
                    refresh,
                  })
                : t("PARTITIONED_SPLIT_MULTIPLIER", "up to {multiplier}x at {refresh} Hz", {
                    multiplier,
                    refresh,
                  })}
            </span>
            <span
              style={{
                color: PARTITIONED_GENERATED_COLOR,
                flexShrink: 0,
                whiteSpace: "nowrap",
              }}
            >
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
