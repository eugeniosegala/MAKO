/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <unistd.h>
#include <cstdio>
#include <fstream>
#include "fg_input_monitor.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string_view>

using namespace mako::layer;
using mako::backend::FrameInput;

namespace {

    void expect(const bool condition, const std::string_view message) {
        if (condition)
            return;
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }

    bool near(const float actual, const float expected) {
        return std::abs(actual - expected) < 0.002F;
    }

    input_event make(const uint16_t type, const uint16_t code, const int32_t value) {
        input_event event{};
        event.type = type;
        event.code = code;
        event.value = value;
        return event;
    }

}

int main() {
    expect(cameraViewFlags(ls::FgCameraView::ThirdPerson) == FrameInput::viewReported, "Third person reports the view alone");
    expect(cameraViewFlags(ls::FgCameraView::FirstPerson) == (FrameInput::viewReported | FrameInput::firstPersonView),
        "First person sets its bit");
    expect(cameraViewFlags(ls::FgCameraView::Automatic) == (FrameInput::viewReported | FrameInput::automaticView),
        "Automatic asks the host to detect the view and leaves the first-person bit clear");
    FgInputAccumulator input;
    input.configure(ls::FgCameraInput::RightStick, ls::FgMovementInput::LeftStick);
    input.axisRange(0, ABS_RX, -32768, 32767, 0);
    input.axisRange(0, ABS_RY, -32768, 32767, 0);
    input.axisRange(0, ABS_X, -32768, 32767, 0);
    input.axisRange(0, ABS_Y, -32768, 32767, 0);
    (void)input.take(10.0, true, true);

    // Half the interval at full right deflection: the summary is the time-weighted mean.
    input.event(0, make(EV_ABS, ABS_RX, 32767), 10.010);
    auto first = input.take(10.020, true, true);
    expect(first.flags == (FrameInput::cameraMapped | FrameInput::movementMapped),
        "Mapped readable controls report both flags");
    expect(near(first.camera[0], 0.5F) && near(first.camera[1], 0.0F),
        "Camera deflection is weighted by the time it was held");
    expect(near(first.movement[0], 0.0F), "An untouched movement stick reads zero");

    // The held stick carries into the next interval.
    auto held = input.take(10.040, true, true);
    expect(near(held.camera[0], 1.0F), "A held stick keeps its deflection across intervals");

    // A resting stick inside the dead zone reads as rest.
    input.event(0, make(EV_ABS, ABS_RX, 2000), 10.040);
    auto rest = input.take(10.060, true, true);
    expect(near(rest.camera[0], 0.0F), "Dead-zone noise reads as rest");

    // Two pads report the same physical stick once: the larger deflection wins.
    input.axisRange(1, ABS_RX, -32768, 32767, 0);
    input.event(0, make(EV_ABS, ABS_RX, 16384), 10.060);
    input.event(1, make(EV_ABS, ABS_RX, 32767), 10.060);
    auto doubled = input.take(10.080, true, true);
    expect(near(doubled.camera[0], 1.0F), "A physical and a virtual pad do not add up");

    // An unreadable control stays unreported.
    auto unreadable = input.take(10.100, false, true);
    expect(unreadable.flags == FrameInput::movementMapped && near(unreadable.camera[0], 0.0F),
        "A control without a readable device is not reported");

    // Two contexts sampling at once, such as a retiring and a new swapchain, each get every event over their own
    // interval instead of splitting the movement between them.
    FgInputAccumulator shared;
    shared.configure(ls::FgCameraInput::Mouse, ls::FgMovementInput::Off);
    int retiring = 0, replacement = 0;
    (void)shared.take(2.000, true, true, &retiring);
    (void)shared.take(2.000, true, true, &replacement);
    shared.event(0, make(EV_REL, REL_X, 100), 2.005);
    const auto retiringFirst = shared.take(2.010, true, true, &retiring);
    shared.event(0, make(EV_REL, REL_X, 100), 2.015);
    const auto replacementWhole = shared.take(2.020, true, true, &replacement);
    const auto retiringSecond = shared.take(2.020, true, true, &retiring);
    expect(near(retiringFirst.camera[0], 10.0F) && near(retiringSecond.camera[0], 10.0F),
        "Each context's interval holds the counts since its own previous sample");
    expect(near(replacementWhole.camera[0], 10.0F),
        "Another context still gets every count over its longer interval");
    // An interval longer than any real frame restarts at rest instead of averaging over the pause.
    shared.event(0, make(EV_REL, REL_X, 500), 2.500);
    const auto paused = shared.take(4.000, true, true, &retiring);
    expect((paused.flags & FrameInput::cameraMapped) != 0 && near(paused.camera[0], 0.0F),
        "A stale interval reports at rest");

    // Mouse counts become counts per millisecond.
    FgInputAccumulator pointer;
    pointer.configure(ls::FgCameraInput::Mouse, ls::FgMovementInput::Wasd);
    (void)pointer.take(1.0, true, true);
    pointer.event(0, make(EV_REL, REL_X, 200), 1.005);
    pointer.event(0, make(EV_REL, REL_Y, -100), 1.006);
    // Holding D and W for the whole second half of the interval.
    pointer.event(1, make(EV_KEY, KEY_D, 1), 1.010);
    pointer.event(1, make(EV_KEY, KEY_W, 1), 1.010);
    auto mouse = pointer.take(1.020, true, true);
    expect((mouse.flags & FrameInput::cameraPointer) != 0, "Mouse camera values are marked as pointer speed");
    expect(near(mouse.camera[0], 10.0F) && near(mouse.camera[1], -5.0F), "Mouse counts are divided by milliseconds");
    expect(near(mouse.movement[0], 0.5F) && near(mouse.movement[1], -0.5F),
        "Keys give a time-weighted direction with forward up the screen");

    // Off reads nothing.
    FgInputAccumulator off;
    off.configure(ls::FgCameraInput::Off, ls::FgMovementInput::Off);
    (void)off.take(1.0, true, true);
    off.event(0, make(EV_REL, REL_X, 500), 1.01);
    expect(off.take(1.02, true, true).flags == 0, "Unmapped controls are never reported");

    // A monitor with both mappings off opens no device.
    expect(FgInputMonitor::shared().sample(ls::FgCameraInput::Off, ls::FgMovementInput::Off).flags == 0,
        "The monitor reads nothing while both mappings are off");

    // Scanning never reopens a node it already checked, whether it matched or not; only a new or recreated
    // node is opened, and sampling itself opens nothing (the presentation path only reads open devices).
    {
        char pattern[] = "/tmp/mako-fg-input-XXXXXX";
        const char* folder = mkdtemp(pattern);
        expect(folder != nullptr, "A temporary device folder is created");
        const std::string root(folder);
        const auto touch = [&](const char* name) { std::ofstream(root + "/" + name) << "not a device"; };
        touch("event0");
        touch("event1");
        touch("mouse0");
        FgInputMonitor monitor(root, false);
        (void)monitor.sample(ls::FgCameraInput::RightStick, ls::FgMovementInput::Off);
        expect(monitor.probeCount() == 0, "Sampling opens no device");
        monitor.scanOnce();
        expect(monitor.probeCount() == 2, "The first scan checks each event node once");
        monitor.scanOnce();
        (void)monitor.sample(ls::FgCameraInput::RightStick, ls::FgMovementInput::Off);
        expect(monitor.probeCount() == 2, "Later scans leave checked nodes closed");
        touch("event2");
        monitor.scanOnce();
        expect(monitor.probeCount() == 3, "A new node is checked once");
        std::remove((root + "/event0").c_str());
        touch("event0");
        monitor.scanOnce();
        expect(monitor.probeCount() == 4, "A recreated node is checked again");
        (void)monitor.sample(ls::FgCameraInput::Mouse, ls::FgMovementInput::Off);
        monitor.scanOnce();
        expect(monitor.probeCount() == 7, "A new mapping checks every node again");
        // A node that cannot be opened yet, as before udev grants a new device's access, is tried on the next pass.
        if (geteuid() != 0) {
            const std::string locked = root + "/event3";
            touch("event3");
            expect(chmod(locked.c_str(), 0) == 0, "A temporary node is made unreadable");
            monitor.scanOnce();
            expect(monitor.probeCount() == 7, "A node that cannot be opened is not recorded as checked");
            expect(chmod(locked.c_str(), 0644) == 0, "The temporary node becomes readable");
            monitor.scanOnce();
            expect(monitor.probeCount() == 8, "A node that becomes readable is checked on the next pass");
            monitor.scanOnce();
            expect(monitor.probeCount() == 8, "A node checked after a refused open is then left closed");
        }
        for (const char* name : {"event0", "event1", "event2", "event3", "mouse0"})
            std::remove((root + "/" + name).c_str());
        rmdir(folder);
    }

    std::cout << "MAKO FG input mapping tests passed\n";
    return 0;
}
