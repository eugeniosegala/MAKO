import { act, cleanup, renderHook } from "@testing-library/react";
import { afterEach, beforeEach, expect, test, vi } from "vitest";

const checkScalingModel = vi.hoisted(() => vi.fn());
const checkFrameGenerationModel = vi.hoisted(() => vi.fn());
vi.mock("../../src/api/makoApi", () => ({
  checkScalingModel,
  checkFrameGenerationModel,
}));

import { useModelStatus } from "../../src/hooks/useModelStatus";
import { getDefaults } from "../../src/config/configSchema";

beforeEach(() => {
  vi.useFakeTimers();
  checkScalingModel.mockReset();
  checkFrameGenerationModel.mockReset();
  checkFrameGenerationModel.mockResolvedValue({
    compatible: true,
    reason: null,
    tested: null,
    branch_advice: null,
  });
  checkScalingModel.mockResolvedValue({ compatible: true, reason: null, tested: null, branch_advice: null });
});
afterEach(() => {
  cleanup();
  vi.useRealTimers();
});
const config = () => ({
  ...getDefaults(),
  frame_generation_model: "lossless-scaling",
  frame_generation_provisioned: false,
  scaling_enabled: true,
  frame_generation_enabled: false,
  scaling_method: "ls1",
  dll: "/user/owned.dll",
});
const settle = () => act(() => vi.advanceTimersByTimeAsync(500));

test("checks a saved LS1 selection without writing it and refreshes after DLL updates", async () => {
  const saved = config();
  const original = { ...saved };
  const { result } = renderHook(() => useModelStatus(saved, true));
  expect(result.current.ls1).toBeNull();
  checkScalingModel.mockResolvedValue({
    compatible: false,
    reason: "ls1-unavailable",
    tested: null,
    branch_advice: null,
  });
  await settle();
  expect(result.current.ls1?.compatible).toBe(false);
  expect(checkScalingModel).toHaveBeenCalledWith(
    saved.dll,
    "ls1",
    saved.scaling_sharpness,
    false,
  );
  checkScalingModel.mockResolvedValue({ compatible: true, reason: null, tested: null, branch_advice: null });
  await act(() => vi.advanceTimersByTimeAsync(30000));
  expect(result.current.ls1?.compatible).toBe(true);
  expect(saved).toEqual(original);
});

test("late replies cannot attach a previous profile's result to the selected model", async () => {
  let resolveOld!: (result: { compatible: boolean }) => void;
  checkScalingModel.mockReturnValueOnce(
    new Promise((resolve) => {
      resolveOld = resolve;
    }),
  );
  const { result, rerender } = renderHook(
    (saved) => useModelStatus(saved, true),
    { initialProps: config() },
  );
  await settle();
  rerender({
    ...config(),
    dll: "/different/profile.dll",
    scaling_method: "ls1-performance",
  });
  expect(result.current.ls1).toBeNull();
  await settle();
  expect(result.current.ls1?.compatible).toBe(true);
  await act(async () => resolveOld({ compatible: false }));
  expect(result.current.ls1?.compatible).toBe(true);
});

test("switching power modes starts a scoped check even with identical model settings", async () => {
  let resolveOld!: (result: { compatible: boolean }) => void;
  checkScalingModel.mockReturnValueOnce(
    new Promise((resolve) => {
      resolveOld = resolve;
    }),
  );
  const saved = config();
  const { result, rerender } = renderHook(
    (mode) => useModelStatus(saved, true, ["game", mode]),
    { initialProps: "handheld" },
  );
  await settle();
  rerender("docked");
  expect(result.current.ls1).toBeNull();
  await settle();
  expect(result.current.ls1?.compatible).toBe(true);
  await act(async () => resolveOld({ compatible: false }));
  expect(result.current.ls1?.compatible).toBe(true);
});

test("debounces sharpness changes and skips probes for Ultra Performance's MAKO Scaler", async () => {
  const { result, rerender } = renderHook(
    (saved) => useModelStatus(saved, true),
    {
      initialProps: config(),
    },
  );
  rerender({ ...config(), scaling_sharpness: 0.25 });
  rerender({ ...config(), scaling_sharpness: 0.75 });
  await settle();
  expect(checkScalingModel).toHaveBeenCalledTimes(1);
  expect(checkScalingModel).toHaveBeenCalledWith(
    config().dll,
    "ls1",
    0.75,
    false,
  );
  rerender({ ...config(), scaling_sharpness: 0.75, ultra_performance: true });
  await settle();
  expect(result.current.ls1).toBeNull();
  expect(checkScalingModel).toHaveBeenCalledTimes(1);
});

test("model-free choices and disabled scaling never start a probe", async () => {
  const { result, rerender } = renderHook(
    (saved) => useModelStatus(saved, true),
    { initialProps: { ...config(), scaling_enabled: false } },
  );
  await settle();
  rerender({ ...config(), scaling_method: "mako" });
  await settle();
  rerender({ ...config(), scaling_method: "native" });
  await settle();
  expect(result.current.ls1).toBeNull();
  expect(checkScalingModel).not.toHaveBeenCalled();
});

test("LS1 stays at FP32 when the global precision changes", async () => {
  const { result, rerender } = renderHook(
    (saved) => useModelStatus(saved, true),
    { initialProps: { ...config(), allow_fp16: true } },
  );
  await settle();
  expect(checkScalingModel).toHaveBeenCalledWith(
    config().dll,
    "ls1",
    config().scaling_sharpness,
    false,
  );
  rerender({ ...config(), allow_fp16: false });
  expect(result.current.ls1?.compatible).toBe(true);
  await settle();
  expect(checkScalingModel).toHaveBeenCalledTimes(1);
  expect(checkFrameGenerationModel).not.toHaveBeenCalled();
});

test("tested state and branch advice pass through, and malformed values become null", async () => {
  checkScalingModel.mockResolvedValue({
    compatible: true,
    reason: null,
    tested: false,
    branch_advice: "lsfg-vk",
  });
  const { result, rerender } = renderHook(
    ({ saved }) => useModelStatus(saved, true),
    { initialProps: { saved: config() } },
  );
  await settle();
  expect(result.current.ls1).toEqual({
    compatible: true,
    reason: null,
    tested: false,
    branch_advice: "lsfg-vk",
  });
  checkScalingModel.mockResolvedValue({
    compatible: true,
    reason: null,
    tested: "no",
    branch_advice: 7,
  });
  rerender({ saved: { ...config(), dll: "/user/replaced.dll" } });
  await settle();
  expect(result.current.ls1).toEqual({
    compatible: true,
    reason: null,
    tested: null,
    branch_advice: null,
  });
});

test("missing inspector RPC is unknown, and unmount stops subsequent polling", async () => {
  checkScalingModel.mockRejectedValue(new Error("old backend"));
  const { result, unmount } = renderHook(() => useModelStatus(config(), true));
  await settle();
  expect(result.current.ls1).toEqual({
    compatible: null,
    reason: "inspection-unavailable",
    tested: null,
    branch_advice: null,
  });
  unmount();
  await act(() => vi.advanceTimersByTimeAsync(60000));
  expect(checkScalingModel).toHaveBeenCalledTimes(1);
});

test("checks enabled families sequentially and keeps their failures independent", async () => {
  checkFrameGenerationModel.mockResolvedValue({
    compatible: false,
    reason: "lsfg-unavailable",
    tested: null,
    branch_advice: null,
  });
  const { result, rerender } = renderHook(
    (saved) => useModelStatus(saved, true),
    {
      initialProps: {
        ...config(),
        frame_generation_provisioned: true,
        frame_generation_enabled: true,
      },
    },
  );
  await settle();
  expect(result.current.ls1?.compatible).toBe(true);
  expect(result.current.lsfg?.compatible).toBe(false);
  expect(checkFrameGenerationModel).toHaveBeenCalledWith(config().dll, true);
  expect(checkFrameGenerationModel.mock.invocationCallOrder[0]).toBeLessThan(
    checkScalingModel.mock.invocationCallOrder[0],
  );
  rerender({
    ...config(),
    frame_generation_provisioned: true,
    frame_generation_enabled: true,
    allow_fp16: false,
  });
  expect(result.current.lsfg).toBeNull();
  await settle();
  expect(checkFrameGenerationModel).toHaveBeenLastCalledWith(
    config().dll,
    false,
  );
  rerender({
    ...config(),
    frame_generation_provisioned: true,
    frame_generation_enabled: true,
    allow_fp16: false,
    ultra_performance: true,
  });
  await settle();
  expect(checkFrameGenerationModel).toHaveBeenLastCalledWith(
    config().dll,
    false,
  );
  rerender({
    ...config(),
    frame_generation_provisioned: true,
    frame_generation_enabled: false,
    allow_fp16: false,
    ultra_performance: true,
  });
  expect(result.current.lsfg?.compatible).toBe(false);
  rerender({
    ...config(),
    frame_generation_provisioned: false,
    frame_generation_enabled: true,
  });
  await settle();
  expect(result.current.lsfg).toBeNull();
  expect(checkFrameGenerationModel).toHaveBeenCalledTimes(3);
});

test("a disabled Renderer and disabled features never probe or retain warnings", async () => {
  const { result, rerender } = renderHook(
    (saved) => useModelStatus(saved, true),
    {
      initialProps: {
        ...config(),
        disable_mako: true,
        frame_generation_provisioned: true,
        frame_generation_enabled: true,
      },
    },
  );
  await settle();
  expect(checkScalingModel).not.toHaveBeenCalled();
  expect(checkFrameGenerationModel).not.toHaveBeenCalled();
  rerender({
    ...config(),
    disable_mako: false,
    scaling_enabled: false,
    frame_generation_enabled: false,
  });
  await settle();
  expect(result.current).toEqual({ ls1: null, lsfg: null });
  expect(checkFrameGenerationModel).not.toHaveBeenCalled();
});

test("probes the selected LSFG model and names only LSFG Next", async () => {
  const lsfg = {
    ...config(),
    scaling_enabled: false,
    frame_generation_provisioned: true,
  };
  const { result, rerender } = renderHook(
    (saved) => useModelStatus(saved, true),
    { initialProps: { ...lsfg, lsfg_model: "lsfg-3.1" } },
  );
  await settle();
  // LSFG 3.1 keeps the two-argument call an older backend accepts.
  expect(checkFrameGenerationModel).toHaveBeenLastCalledWith(config().dll, true);
  checkFrameGenerationModel.mockResolvedValue({
    compatible: false,
    reason: "lsfg-next-unavailable",
    tested: null,
    branch_advice: "public",
  });
  rerender({ ...lsfg, lsfg_model: "lsfg-next" });
  // The LSFG 3.1 result never describes LSFG Next.
  expect(result.current.lsfg).toBeNull();
  await settle();
  expect(checkFrameGenerationModel).toHaveBeenLastCalledWith(
    config().dll,
    true,
    "lsfg-next",
  );
  expect(result.current.lsfg).toEqual({
    compatible: false,
    reason: "lsfg-next-unavailable",
    tested: null,
    branch_advice: "public",
  });
  rerender({ ...lsfg, lsfg_model: "lsfg-next", allow_fp16: false });
  await settle();
  expect(checkFrameGenerationModel).toHaveBeenLastCalledWith(
    config().dll,
    false,
    "lsfg-next",
  );
  // MAKO FG keeps the saved LSFG Next choice without probing it.
  rerender({ ...lsfg, lsfg_model: "lsfg-next", frame_generation_model: "mako-fg" });
  await settle();
  expect(result.current.lsfg).toBeNull();
  expect(checkFrameGenerationModel).toHaveBeenCalledTimes(3);
});

test("an older backend that rejects the LSFG model leaves LSFG Next unverified", async () => {
  checkFrameGenerationModel.mockRejectedValue(new Error("takes 3 positional arguments"));
  const { result } = renderHook(() =>
    useModelStatus(
      {
        ...config(),
        scaling_enabled: false,
        frame_generation_provisioned: true,
        lsfg_model: "lsfg-next",
      },
      true,
    ),
  );
  await settle();
  expect(result.current.lsfg).toEqual({
    compatible: null,
    reason: "inspection-unavailable",
    tested: null,
    branch_advice: null,
  });
});
