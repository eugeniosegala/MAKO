import { findModuleExport } from "@decky/ui";

interface Registration {
  unregister(): void;
}

interface ControllerFlow {
  controller_index: number;
  flow_mode: number;
}

interface SteamReply<T> {
  BSuccess(): boolean;
  Body(): { toObject(): T };
}

interface ButtonState {
  controller_index: number;
  left_stick_click?: boolean;
  right_stick_click?: boolean;
}

interface ControllerInputService {
  GetControllerList(
    request: object,
  ): Promise<SteamReply<{ controllers?: { controller_index: number }[] }>>;
  RegisterForNotifyButtonStateChanged(
    callback: (message: SteamReply<ButtonState>) => void,
  ): Registration | null;
  RegisterForNotifyControllerListChanged(
    callback: () => void,
  ): Registration | null;
  StartControllerStateFlow(
    request: ControllerFlow,
  ): Promise<SteamReply<object>>;
  EndControllerStateFlow(request: ControllerFlow): Promise<SteamReply<object>>;
}

const reportFailure = (error: unknown) =>
  console.error("MAKO Decky: recording controller input unavailable", error);

/** Steam Input can read a Steam Controller without exposing an evdev gamepad. */
export function registerRecordingControllerInput(onPress: () => void) {
  const api = findModuleExport(
    (value) =>
      typeof value?.GetControllerList === "function" &&
      typeof value?.RegisterForNotifyButtonStateChanged === "function" &&
      typeof value?.RegisterForNotifyControllerListChanged === "function" &&
      typeof value?.StartControllerStateFlow === "function" &&
      typeof value?.EndControllerStateFlow === "function",
  ) as ControllerInputService | undefined;
  if (!api) return null;

  let armed = false;
  let disposed = false;
  let revision = 0;
  const controllers = new Map<number, { held: boolean; started: boolean }>();
  // Steam's button-only flow. Axes and gyro feeds are unnecessary here.
  const flow = (index: number): ControllerFlow => ({
    controller_index: index,
    flow_mode: 0,
  });
  const end = (index: number) => {
    void api.EndControllerStateFlow(flow(index)).catch(reportFailure);
  };
  const stop = (index: number) => {
    const controller = controllers.get(index);
    controllers.delete(index);
    if (controller?.started) end(index);
  };

  async function refresh() {
    const current = ++revision;
    try {
      const response = await api!.GetControllerList({});
      if (!armed || disposed || current !== revision || !response.BSuccess())
        return;
      const indices = new Set(
        (response.Body().toObject().controllers ?? [])
          .map((controller) => controller.controller_index)
          .filter((index) => Number.isInteger(index) && index >= 0),
      );
      for (const index of controllers.keys())
        if (!indices.has(index)) stop(index);
      for (const index of indices) {
        if (controllers.has(index)) continue;
        const controller = { held: false, started: false };
        controllers.set(index, controller);
        void api!
          .StartControllerStateFlow(flow(index))
          .then((result) => {
            if (!result.BSuccess()) {
              if (controllers.get(index) === controller)
                controllers.delete(index);
              reportFailure("Steam refused the button feed");
            } else if (controllers.get(index) !== controller) {
              end(index);
            } else {
              controller.started = true;
            }
          })
          .catch((error) => {
            if (controllers.get(index) === controller)
              controllers.delete(index);
            reportFailure(error);
          });
      }
    } catch (error) {
      reportFailure(error);
    }
  }

  const buttons = api.RegisterForNotifyButtonStateChanged((message) => {
    const state = message.Body().toObject();
    const controller = controllers.get(state.controller_index);
    if (!armed || !controller) return;
    const both = !!state.left_stick_click && !!state.right_stick_click;
    const pressed = both && !controller.held;
    controller.held = both;
    if (pressed) onPress();
  });
  const list = api.RegisterForNotifyControllerListChanged(() => {
    if (armed) void refresh();
  });
  if (!buttons || !list) {
    buttons?.unregister();
    list?.unregister();
    return null;
  }

  return {
    get active() {
      return controllers.size > 0;
    },
    setArmed(value: boolean) {
      if (disposed || value === armed) return;
      armed = value;
      if (armed) void refresh();
      else {
        ++revision;
        for (const index of controllers.keys()) stop(index);
      }
    },
    dispose() {
      disposed = true;
      armed = false;
      ++revision;
      buttons.unregister();
      list.unregister();
      for (const index of controllers.keys()) stop(index);
    },
  };
}
