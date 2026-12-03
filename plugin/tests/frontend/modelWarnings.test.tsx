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
const failed = (family: "lsfg" | "ls1", advice: string | null = "lsfg-vk") =>
  status(false, `${family}-unavailable`, null, advice);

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
  expect(result.current.warning).toMatchObject({
    lsfgIncompatible: false,
    ls1Incompatible: false,
    lsfgUntested: false,
    ls1Untested: false,
    branchAdvice: null,
  });
  expect(result.current.lsfg).toBe(passed);
});

test("a failed check warns, keeps the status for greying, and suggests the branch", () => {
  const saved = config();
  const before = { ...saved };
  const { result } = mount({ config: saved, lsfg: failed("lsfg"), ls1: passed });
  expect(result.current.warning).toMatchObject({
    lsfgIncompatible: true,
    ls1Incompatible: false,
    branchAdvice: "lsfg-vk",
  });
  expect(result.current.lsfg?.compatible).toBe(false);
  // The hook never edits the profile: the saved LSFG choice stays selected.
  expect(saved).toEqual(before);
});

test("untested shaders warn without disabling the model", () => {
  const { result } = mount({ config: config(), lsfg: untested, ls1: passed });
  expect(result.current.warning).toMatchObject({
    lsfgIncompatible: false,
    lsfgUntested: true,
    ls1Untested: false,
    branchAdvice: "lsfg-vk",
  });
  expect(result.current.lsfg?.compatible).toBe(true);
});

test("a player already on the branch gets the warning without the tip", () => {
  const { result } = mount({
    config: config(),
    lsfg: status(true, null, false, null),
    ls1: failed("ls1", null),
  });
  expect(result.current.warning).toMatchObject({
    lsfgUntested: true,
    ls1Incompatible: true,
    branchAdvice: null,
  });
});

test("the saved choice resumes once a later check passes", () => {
  const view = mount({ config: config(), lsfg: failed("lsfg") });
  expect(view.result.current.warning.lsfgIncompatible).toBe(true);
  view.rerender({ config: config(), lsfg: passed });
  expect(view.result.current.warning).toMatchObject({
    lsfgIncompatible: false,
    branchAdvice: null,
  });
  expect(view.result.current.lsfg).toBe(passed);
});

test("a missing DLL keeps the choices with only the missing-DLL warning", () => {
  const { result } = mount({
    config: config(),
    dllMissing: true,
    lsfg: failed("lsfg"),
    ls1: untested,
  });
  expect(result.current.warning).toMatchObject({
    dllMissing: true,
    lsfgIncompatible: false,
    ls1Untested: false,
    branchAdvice: null,
  });
});

test("statuses for hidden pickers raise no warning", () => {
  const { result } = mount({
    config: config({
      frame_generation_model: "mako-fg",
      ultra_performance: true,
    }),
    lsfg: failed("lsfg"),
    ls1: untested,
  });
  expect(result.current.warning).toMatchObject({
    dllMissing: false,
    lsfgIncompatible: false,
    ls1Untested: false,
    branchAdvice: null,
  });
  expect(result.current.lsfg).toBeNull();
  expect(result.current.ls1).toBeNull();
});

test("advice comes only from a family that has a problem", () => {
  const { result } = mount({
    config: config(),
    lsfg: status(true, null, true, "lsfg-vk"),
    ls1: passed,
  });
  expect(result.current.warning.branchAdvice).toBeNull();
});

test("nothing is reported while checks are disabled", () => {
  const { result } = mount({
    config: config(),
    enabled: false,
    dllMissing: true,
    lsfg: failed("lsfg"),
  });
  expect(result.current.warning).toMatchObject({
    dllMissing: false,
    lsfgIncompatible: false,
    branchAdvice: null,
  });
  expect(result.current.lsfg).toBeNull();
});
