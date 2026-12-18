import { cleanup, renderHook } from "@testing-library/react";
import { afterEach, expect, test } from "vitest";
import type { ModelStatusResult } from "../../src/api/makoApi";
import { useModelWarnings } from "../../src/hooks/useModelWarnings";
import {
  getDefaults,
  type ConfigurationData,
  type ConfigurationPatch,
} from "../../src/config/configSchema";

afterEach(cleanup);

const lossless: ConfigurationPatch = {
  frame_generation_provisioned: true,
  frame_generation_model: "lossless-scaling",
  scaling_enabled: true,
  scaling_method: "ls1",
};
const status = (
  compatible: boolean | null,
  reason: string | null,
  tested: boolean | null = null,
  branch_advice: string | null = null,
): ModelStatusResult => ({ compatible, reason, tested, branch_advice });
const passed = status(true, null, true);
const untested = status(true, null, false, "lsfg-vk");
const unverified = status(null, "inspection-unavailable");
const dllUnavailable = status(false, "dll-unavailable", null, "lsfg-vk");
const failed = (
  family: "lsfg" | "lsfg-next" | "ls1",
  advice: string | null = "lsfg-vk",
) =>
  status(false, `${family}-unavailable`, null, advice);
const none = {
  missing: false,
  incompatible: false,
  lsfgNextUnavailable: false,
  untested: false,
  unverified: false,
  branchAdvice: null,
};

interface Props {
  config: ConfigurationData;
  enabled?: boolean;
  dllMissing?: boolean;
  lsfg?: ModelStatusResult | null;
  ls1?: ModelStatusResult | null;
}
function mount(initial: Props) {
  return renderHook(
    ({ config, enabled = true, dllMissing = false, lsfg = null, ls1 = null }: Props) =>
      useModelWarnings({ config, enabled, dllMissing, lsfg, ls1 }),
    { initialProps: initial },
  );
}
const config = (changes: ConfigurationPatch = {}) => ({
  ...getDefaults(),
  ...lossless,
  ...changes,
});

test("tested models raise no warning", () => {
  const { result } = mount({ config: config(), lsfg: passed, ls1: passed });
  expect(result.current).toEqual({ frameGeneration: none, scaling: none });
});

test("a failed check warns its own picker and suggests the branch", () => {
  const saved = config();
  const before = { ...saved };
  const { result } = mount({ config: saved, lsfg: failed("lsfg"), ls1: passed });
  expect(result.current.frameGeneration).toEqual({
    ...none,
    incompatible: true,
    branchAdvice: "lsfg-vk",
  });
  expect(result.current.scaling).toEqual(none);
  // The hook never edits the profile: the saved LSFG choice stays selected.
  expect(saved).toEqual(before);
});

test("untested shaders warn with the branch tip", () => {
  const { result } = mount({ config: config(), lsfg: passed, ls1: untested });
  expect(result.current.frameGeneration).toEqual(none);
  expect(result.current.scaling).toEqual({
    ...none,
    untested: true,
    branchAdvice: "lsfg-vk",
  });
});

test("a player already on the branch gets the warning without the tip", () => {
  const { result } = mount({
    config: config(),
    lsfg: status(true, null, false, null),
    ls1: failed("ls1", null),
  });
  expect(result.current.frameGeneration).toEqual({ ...none, untested: true });
  expect(result.current.scaling).toEqual({ ...none, incompatible: true });
});

test("the saved choice resumes once a later check passes", () => {
  const view = mount({ config: config(), lsfg: failed("lsfg") });
  expect(view.result.current.frameGeneration.incompatible).toBe(true);
  view.rerender({ config: config(), lsfg: passed });
  expect(view.result.current.frameGeneration).toEqual(none);
});

test("a detected missing DLL warns each visible picker without model problems", () => {
  const { result } = mount({
    config: config(),
    dllMissing: true,
    lsfg: failed("lsfg"),
    ls1: untested,
  });
  expect(result.current).toEqual({
    frameGeneration: { ...none, missing: true },
    scaling: { ...none, missing: true },
  });
});

test("a model check's missing DLL warns only that picker and never suggests a branch", () => {
  const { result } = mount({
    config: config(),
    lsfg: dllUnavailable,
    ls1: passed,
  });
  expect(result.current.frameGeneration).toEqual({ ...none, missing: true });
  expect(result.current.scaling).toEqual(none);
});

test("an inconclusive check is reported as unverified", () => {
  const { result } = mount({ config: config(), lsfg: unverified, ls1: null });
  expect(result.current.frameGeneration).toEqual({ ...none, unverified: true });
  expect(result.current.scaling).toEqual(none);
});

test("hidden pickers raise no warning, even with the DLL missing", () => {
  const { result } = mount({
    config: config({
      frame_generation_model: "mako-fg",
      ultra_performance: true,
    }),
    dllMissing: true,
    lsfg: failed("lsfg"),
    ls1: untested,
  });
  expect(result.current).toEqual({ frameGeneration: none, scaling: none });
  const unprovisioned = mount({
    config: config({ frame_generation_provisioned: false, scaling_enabled: false }),
    dllMissing: true,
  });
  expect(unprovisioned.result.current).toEqual({
    frameGeneration: none,
    scaling: none,
  });
});

test("advice comes only from a family that has a problem", () => {
  const { result } = mount({
    config: config(),
    lsfg: status(true, null, true, "lsfg-vk"),
    ls1: passed,
  });
  expect(result.current.frameGeneration.branchAdvice).toBeNull();
});

test("nothing is reported while checks are disabled", () => {
  const { result } = mount({
    config: config(),
    enabled: false,
    dllMissing: true,
    lsfg: failed("lsfg"),
  });
  expect(result.current).toEqual({ frameGeneration: none, scaling: none });
});

test("LSFG Next that this Lossless Scaling version lacks has its own warning and the default-branch tip", () => {
  const next = config({ lsfg_model: "lsfg-next" });
  const { result } = mount({
    config: next,
    lsfg: failed("lsfg-next", "public"),
    ls1: passed,
  });
  expect(result.current.frameGeneration).toEqual({
    ...none,
    lsfgNextUnavailable: true,
    branchAdvice: "public",
  });
  expect(result.current.scaling).toEqual(none);
});

test("LSFG Next shares the LSFG missing, untested and unverified notices", () => {
  const next = config({ lsfg_model: "lsfg-next" });
  const missing = mount({ config: next, dllMissing: true, lsfg: failed("lsfg-next") });
  expect(missing.result.current.frameGeneration).toEqual({ ...none, missing: true });
  const tested = mount({ config: next, lsfg: status(true, null, false, null) });
  expect(tested.result.current.frameGeneration).toEqual({ ...none, untested: true });
  const inconclusive = mount({ config: next, lsfg: unverified });
  expect(inconclusive.result.current.frameGeneration).toEqual({
    ...none,
    unverified: true,
  });
  // LSFG Next saved behind MAKO FG raises nothing.
  const hidden = mount({
    config: config({ lsfg_model: "lsfg-next", frame_generation_model: "mako-fg" }),
    dllMissing: true,
    lsfg: failed("lsfg-next", "public"),
  });
  expect(hidden.result.current.frameGeneration).toEqual(none);
});

test("a failed LSFG 3.1 check keeps the LSFG 3.1 notice", () => {
  const { result } = mount({
    config: config({ lsfg_model: "lsfg-3.1" }),
    lsfg: failed("lsfg"),
  });
  expect(result.current.frameGeneration).toEqual({
    ...none,
    incompatible: true,
    branchAdvice: "lsfg-vk",
  });
});
