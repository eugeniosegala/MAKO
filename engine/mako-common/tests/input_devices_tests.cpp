/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mako-common/helpers/input_devices.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>

#include <sys/stat.h>
#include <unistd.h>

namespace {
    void expect(const bool condition, const std::string_view message) {
        if (condition)
            return;
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }

    void write(const std::filesystem::path& path, const std::string& text) {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path) << text << '\n';
    }
}

int main() {
    using namespace ls;
    expect(fgInputKindsNeeded(FgCameraInput::Off, FgMovementInput::Off) == 0, "Both controls off read nothing");
    expect(fgInputKindsNeeded(FgCameraInput::Mouse, FgMovementInput::Wasd) == (fgInputPointer | fgInputKeys),
        "Mouse and keys read a pointer and a keyboard");
    expect(fgInputKindsNeeded(FgCameraInput::RightStick, FgMovementInput::LeftStick) == fgInputPad,
        "Sticks read a gamepad");

    char pattern[] = "/tmp/mako-input-access-XXXXXX";
    const char* folder = mkdtemp(pattern);
    expect(folder != nullptr, "A temporary folder is created");
    const std::filesystem::path root(folder);
    const auto devices = root / "dev", sysfs = root / "sys";
    // sysfs prints the most significant 64-bit word first.
    const auto device = [&](const std::string& name, const std::string& key, const std::string& abs,
            const std::string& rel) {
        write(devices / name, "");
        const auto capabilities = sysfs / name / "device" / "capabilities";
        write(capabilities / "key", key);
        write(capabilities / "abs", abs);
        write(capabilities / "rel", rel);
    };
    device("event0", "1000000000000 0 0 0 0", "3", "0");   // BTN_GAMEPAD (304), ABS_X and ABS_Y
    device("event1", "1c0020000", "0", "0");               // KEY_W, KEY_A, KEY_S and KEY_D
    device("event2", "0", "0", "3");                       // REL_X and REL_Y
    device("event3", "0", "3", "0");                       // axes without a gamepad button: not a pad
    write(devices / "mouse0", "");

    auto access = fgInputDeviceAccess(devices, sysfs);
    expect(access.present == (fgInputPad | fgInputKeys | fgInputPointer), "Each kind is recognised from sysfs");
    expect(access.readable == access.present, "Readable nodes are reported readable");

    if (geteuid() != 0) {
        // Most desktop distributions let the user read gamepads but not keyboards or mice.
        expect(chmod((devices / "event1").c_str(), 0) == 0 && chmod((devices / "event2").c_str(), 0) == 0,
            "Keyboard and mouse nodes are made unreadable");
        access = fgInputDeviceAccess(devices, sysfs);
        expect(access.present == (fgInputPad | fgInputKeys | fgInputPointer), "Unreadable devices are still present");
        expect(access.readable == fgInputPad, "Only the gamepad stays readable");
    }

    const auto missing = fgInputDeviceAccess(root / "absent", sysfs);
    expect(missing.present == 0 && missing.readable == 0, "A missing device folder reports nothing");

    std::filesystem::remove_all(root);
    std::cout << "MAKO FG input device access tests passed\n";
    return 0;
}
