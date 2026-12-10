/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "mako-common/configuration/config.hpp"

#include <cstdint>
#include <filesystem>

#include <linux/input.h>

namespace ls {

    /// The kinds of evdev device MAKO FG's mapped controls read. The Renderer
    /// classifies devices it opens, and the Qt app those the user may read,
    /// by the same capabilities.
    enum FgInputDeviceKind : uint8_t {
        fgInputPad = 1,       // ABS_X and ABS_Y with a gamepad or joystick button
        fgInputPointer = 2,   // REL_X and REL_Y
        fgInputKeys = 4,      // KEY_W, KEY_A, KEY_S and KEY_D
    };

    /// The device kinds a mapping reads; 0 when both controls are off.
    [[nodiscard]] constexpr uint8_t fgInputKindsNeeded(
            const FgCameraInput camera, const FgMovementInput movement) noexcept {
        uint8_t kinds = 0;
        if (camera == FgCameraInput::Mouse) kinds |= fgInputPointer;
        else if (camera != FgCameraInput::Off) kinds |= fgInputPad;
        if (movement == FgMovementInput::Wasd || movement == FgMovementInput::Arrows) kinds |= fgInputKeys;
        else if (movement != FgMovementInput::Off) kinds |= fgInputPad;
        return kinds;
    }

    /// The kinds a device provides. `has(type, code)` reports one capability
    /// bit: type EV_ABS, EV_REL or EV_KEY with that event code.
    template<typename Has>
    [[nodiscard]] uint8_t fgInputDeviceKind(Has&& has) {
        uint8_t kind = 0;
        if (has(EV_ABS, ABS_X) && has(EV_ABS, ABS_Y) &&
                (has(EV_KEY, BTN_GAMEPAD) || has(EV_KEY, BTN_JOYSTICK)))
            kind |= fgInputPad;
        if (has(EV_REL, REL_X) && has(EV_REL, REL_Y))
            kind |= fgInputPointer;
        if (has(EV_KEY, KEY_W) && has(EV_KEY, KEY_A) && has(EV_KEY, KEY_S) && has(EV_KEY, KEY_D))
            kind |= fgInputKeys;
        return kind;
    }

    /// The kinds of connected input device, and those this user may read.
    struct FgInputDeviceAccess {
        uint8_t present{0};
        uint8_t readable{0};
    };

    /// Classify every event device from its sysfs capabilities, without
    /// opening it, and check whether this process's user may read its node.
    /// The Renderer opens nodes as the game's user, so a kind that is present
    /// but never readable cannot reach MAKO FG. Never throws.
    [[nodiscard]] FgInputDeviceAccess fgInputDeviceAccess(
        const std::filesystem::path& devices = "/dev/input",
        const std::filesystem::path& sysfs = "/sys/class/input");

}
