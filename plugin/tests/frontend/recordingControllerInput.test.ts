import { beforeEach, describe, expect, test, vi } from "vitest";

const { findModuleExport } = vi.hoisted(() => ({ findModuleExport: vi.fn() }));
vi.mock("@decky/ui", () => ({ findModuleExport }));

import { registerRecordingControllerInput } from "../../src/utils/recordingControllerInput";

const reply = <T>(data: T) => ({
  BSuccess: () => true,
  Body: () => ({ toObject: () => data }),
});
const flush = async () => {
  await Promise.resolve();
  await Promise.resolve();
};

describe("recording through Steam Input", () => {
  let buttons: (message: ReturnType<typeof reply<object>>) => void;
  let listChanged: () => void;
  const stopButtons = vi.fn();
  const stopList = vi.fn();
  const start = vi.fn();
  const end = vi.fn();
  const list = vi.fn();
  const press = vi.fn();
  const button = (index: number, left: boolean, right: boolean) =>
    buttons(
      reply({
        controller_index: index,
        left_stick_click: left,
        right_stick_click: right,
      }),
    );

  beforeEach(() => {
    vi.clearAllMocks();
    list.mockResolvedValue(reply({ controllers: [{ controller_index: 0 }] }));
    start.mockResolvedValue(reply({}));
    end.mockResolvedValue(reply({}));
    findModuleExport.mockReturnValue({
      GetControllerList: list,
      StartControllerStateFlow: start,
      EndControllerStateFlow: end,
      RegisterForNotifyButtonStateChanged: (callback: typeof buttons) => {
        buttons = callback;
        return { unregister: stopButtons };
      },
      RegisterForNotifyControllerListChanged: (callback: () => void) => {
        listChanged = callback;
        return { unregister: stopList };
      },
    });
  });

  test("a controller without an evdev device saves once per stick chord", async () => {
    const input = registerRecordingControllerInput(press)!;
    expect(list).not.toHaveBeenCalled();
    input.setArmed(true);
    await flush();
    expect(start).toHaveBeenCalledWith({ controller_index: 0, flow_mode: 0 });
    button(0, true, false);
    button(0, true, true);
    button(0, true, true);
    expect(press).toHaveBeenCalledTimes(1);
    button(0, false, true);
    button(0, true, true);
    expect(press).toHaveBeenCalledTimes(2);
    input.setArmed(false);
    button(0, true, true);
    expect(press).toHaveBeenCalledTimes(2);
    expect(end).toHaveBeenCalledWith({ controller_index: 0, flow_mode: 0 });
    input.dispose();
    expect(stopButtons).toHaveBeenCalledOnce();
    expect(stopList).toHaveBeenCalledOnce();
    expect(end).toHaveBeenCalledOnce();
  });

  test("hotplug preserves each controller's own stick state", async () => {
    const input = registerRecordingControllerInput(press)!;
    input.setArmed(true);
    await flush();
    list.mockResolvedValue(
      reply({
        controllers: [{ controller_index: 0 }, { controller_index: 1 }],
      }),
    );
    listChanged();
    await flush();
    button(0, true, false);
    button(1, false, true);
    expect(press).not.toHaveBeenCalled();
    button(1, true, true);
    expect(press).toHaveBeenCalledOnce();
    list.mockResolvedValue(reply({ controllers: [{ controller_index: 0 }] }));
    listChanged();
    await flush();
    expect(end).toHaveBeenCalledWith({ controller_index: 1, flow_mode: 0 });
    button(1, true, true);
    expect(press).toHaveBeenCalledOnce();
    input.dispose();
  });

  test("unloading during discovery never starts a button stream", async () => {
    let resolve!: (value: ReturnType<typeof reply<object>>) => void;
    list.mockReturnValue(
      new Promise((done) => {
        resolve = done;
      }),
    );
    const input = registerRecordingControllerInput(press)!;
    input.setArmed(true);
    input.dispose();
    resolve(reply({ controllers: [{ controller_index: 0 }] }));
    await flush();
    expect(start).not.toHaveBeenCalled();
  });

  test("a stream that starts after unload is released exactly once", async () => {
    let resolve!: (value: ReturnType<typeof reply<object>>) => void;
    start.mockReturnValue(
      new Promise((done) => {
        resolve = done;
      }),
    );
    const input = registerRecordingControllerInput(press)!;
    input.setArmed(true);
    await flush();
    input.dispose();
    expect(end).not.toHaveBeenCalled();
    resolve(reply({}));
    await flush();
    expect(end).toHaveBeenCalledOnce();
  });

  test("a missing Steam Input service keeps the evdev fallback available", () => {
    findModuleExport.mockReturnValue(undefined);
    expect(registerRecordingControllerInput(press)).toBeNull();
  });

  test("a refused native feed releases the evdev fallback without ending an unowned feed", async () => {
    vi.spyOn(console, "error").mockImplementation(() => {});
    start.mockResolvedValue({ BSuccess: () => false });
    const input = registerRecordingControllerInput(press)!;
    input.setArmed(true);
    await flush();
    expect(input.active).toBe(false);
    button(0, true, true);
    expect(press).not.toHaveBeenCalled();
    input.dispose();
    expect(end).not.toHaveBeenCalled();
  });
});
