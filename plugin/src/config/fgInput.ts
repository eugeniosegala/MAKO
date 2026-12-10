import t from "../i18n/i18n";

/** Optional camera control MAKO FG reads; `fg_camera_input` in the shared schema. */
export type FgCameraInput = "off" | "right-stick" | "left-stick" | "mouse";
/** Optional movement control MAKO FG reads; `fg_movement_input` in the shared schema. */
export type FgMovementInput =
  | "off"
  | "left-stick"
  | "right-stick"
  | "wasd"
  | "arrows";

export const FG_CAMERA_INPUT_CHOICES: readonly FgCameraInput[] = [
  "off",
  "right-stick",
  "left-stick",
  "mouse",
];
export const FG_MOVEMENT_INPUT_CHOICES: readonly FgMovementInput[] = [
  "off",
  "left-stick",
  "right-stick",
  "wasd",
  "arrows",
];

/** Unknown saved values read as Off, which reads no input. */
export function effectiveFgCameraInput(value: unknown): FgCameraInput {
  return FG_CAMERA_INPUT_CHOICES.includes(value as FgCameraInput)
    ? (value as FgCameraInput)
    : "off";
}

export function effectiveFgMovementInput(value: unknown): FgMovementInput {
  return FG_MOVEMENT_INPUT_CHOICES.includes(value as FgMovementInput)
    ? (value as FgMovementInput)
    : "off";
}

export function fgInputLabel(value: FgCameraInput | FgMovementInput): string {
  switch (value) {
    case "right-stick":
      return t("CONFIG_FG_INPUT_RIGHT_STICK", "Right stick");
    case "left-stick":
      return t("CONFIG_FG_INPUT_LEFT_STICK", "Left stick");
    case "mouse":
      return t("CONFIG_FG_INPUT_MOUSE", "Mouse");
    case "wasd":
      return t("CONFIG_FG_INPUT_WASD", "WASD keys");
    case "arrows":
      return t("CONFIG_FG_INPUT_ARROWS", "Arrow keys");
    default:
      return t("CONFIG_FG_INPUT_OFF", "Off");
  }
}
