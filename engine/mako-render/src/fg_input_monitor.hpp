/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "mako-backend/mako.hpp"
#include "mako-common/configuration/config.hpp"
#include "mako-common/helpers/input_devices.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <iostream>
#include <linux/input.h>
#include <map>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace mako::layer {

    /// Summarises the controls a profile maps for MAKO FG over each real-frame
    /// interval: the time-weighted mean stick deflection, key direction or mouse
    /// speed. It holds no devices; FgInputMonitor feeds it evdev events.
    class FgInputAccumulator {
    public:
        using Seconds = double;
        enum class Stick : uint8_t { Left, Right };
        static constexpr size_t maximumDevices = 32;
        /// Contexts sampled at once, such as a retiring and a new swapchain.
        static constexpr size_t maximumConsumers = 8;
        /// A longer interval starts afresh instead of averaging over a pause.
        static constexpr Seconds maximumIntervalSeconds = 1.0;

        void configure(const ls::FgCameraInput camera, const ls::FgMovementInput movement) {
            if (camera == this->camera && movement == this->movement)
                return;
            this->camera = camera;
            this->movement = movement;
            this->reset();
        }

        /// Records a stick axis range for one device; flat values below it read as rest.
        void axisRange(const size_t device, const uint16_t code,
                const int32_t minimum, const int32_t maximum, const int32_t flat) {
            if (device >= maximumDevices)
                return;
            if (auto* axis = this->axis(device, code)) {
                axis->minimum = minimum;
                axis->maximum = maximum;
                const double half = std::max(1.0, 0.5 * (static_cast<double>(maximum) - minimum));
                // Some pads report no dead zone. A tenth of the travel keeps a resting stick at rest.
                axis->flat = std::clamp(static_cast<double>(flat) / half, 0.1, 0.5);
                axis->value = 0.0;
            }
        }

        void forget(const size_t device) {
            if (device >= maximumDevices)
                return;
            this->devices[device] = {};
        }

        void event(const size_t device, const input_event& value, const Seconds when) {
            this->advance(when);
            if (value.type == EV_ABS) {
                if (auto* axis = device < maximumDevices ? this->axis(device, value.code) : nullptr)
                    axis->value = axis->normalised(value.value);
            } else if (value.type == EV_REL) {
                if (value.code == REL_X) this->pointerTotal[0] += value.value;
                if (value.code == REL_Y) this->pointerTotal[1] += value.value;
            } else if (value.type == EV_KEY && device < maximumDevices) {
                auto& keys = this->devices[device].keys;
                const bool pressed = value.value != 0;
                switch (value.code) {
                    case KEY_W: keys[0] = pressed; break;
                    case KEY_A: keys[1] = pressed; break;
                    case KEY_S: keys[2] = pressed; break;
                    case KEY_D: keys[3] = pressed; break;
                    case KEY_UP: keys[4] = pressed; break;
                    case KEY_LEFT: keys[5] = pressed; break;
                    case KEY_DOWN: keys[6] = pressed; break;
                    case KEY_RIGHT: keys[7] = pressed; break;
                    default: break;
                }
            }
        }

        /// Ends `consumer`'s current interval at `when` and returns its summary.
        /// Each consumer (one per MAKO FG context) has its own interval, so two
        /// swapchains presenting at once, such as one being replaced, each get
        /// every event. The flags say which mapped controls had a readable device.
        [[nodiscard]] backend::FrameInput take(const Seconds when,
                const bool cameraReadable, const bool movementReadable,
                const void* const consumer = nullptr) {
            this->advance(when);
            auto& current = this->interval(consumer);
            backend::FrameInput result;
            // A consumer's first sample has no elapsed time: it reports which controls are readable, at rest.
            // So does one whose interval outlasted any real frame, such as a context whose address a new one
            // took over, or a game that stopped presenting.
            if (current.started && when - *current.started > maximumIntervalSeconds)
                current.started.reset();
            const double span = current.started ? when - *current.started : 0.0;
            std::array<double, 8> integral{};
            std::array<double, 2> pointer{};
            for (size_t i = 0; i < integral.size(); ++i)
                integral[i] = this->integralTotal[i] - current.integral[i];
            for (size_t i = 0; i < pointer.size(); ++i)
                pointer[i] = this->pointerTotal[i] - current.pointer[i];
            if (this->camera != ls::FgCameraInput::Off && cameraReadable) {
                result.flags |= backend::FrameInput::cameraMapped;
                if (span <= 0.0) {
                    if (this->camera == ls::FgCameraInput::Mouse)
                        result.flags |= backend::FrameInput::cameraPointer;
                } else if (this->camera == ls::FgCameraInput::Mouse) {
                    result.flags |= backend::FrameInput::cameraPointer;
                    const double milliseconds = 1000.0 * span;
                    result.camera = {clampPointer(pointer[0] / milliseconds),
                                     clampPointer(pointer[1] / milliseconds)};
                } else {
                    const size_t base = this->camera == ls::FgCameraInput::LeftStick ? 0 : 2;
                    result.camera = {static_cast<float>(integral[base] / span),
                                     static_cast<float>(integral[base + 1] / span)};
                }
            }
            if (this->movement != ls::FgMovementInput::Off && movementReadable) {
                result.flags |= backend::FrameInput::movementMapped;
            }
            if (this->movement != ls::FgMovementInput::Off && movementReadable && span > 0.0) {
                const size_t base = this->movement == ls::FgMovementInput::LeftStick ? 0
                    : this->movement == ls::FgMovementInput::RightStick ? 2
                    : this->movement == ls::FgMovementInput::Wasd ? 4 : 6;
                result.movement = {static_cast<float>(integral[base] / span),
                                   static_cast<float>(integral[base + 1] / span)};
            }
            current.integral = this->integralTotal;
            current.pointer = this->pointerTotal;
            current.started = when;
            return result;
        }

        void reset() {
            this->integralTotal.fill(0.0);
            this->pointerTotal = {};
            this->intervals = {};
            this->latest.reset();
        }

        [[nodiscard]] ls::FgCameraInput cameraMapping() const { return this->camera; }
        [[nodiscard]] ls::FgMovementInput movementMapping() const { return this->movement; }

    private:
        struct Axis {
            int32_t minimum{-32768};
            int32_t maximum{32767};
            double flat{0.1};
            double value{0.0};
            [[nodiscard]] double normalised(const int32_t raw) const {
                const double centre = 0.5 * (static_cast<double>(minimum) + maximum);
                const double half = std::max(1.0, 0.5 * (static_cast<double>(maximum) - minimum));
                const double position = std::clamp((raw - centre) / half, -1.0, 1.0);
                const double magnitude = std::abs(position);
                if (magnitude <= flat)
                    return 0.0;
                return std::copysign((magnitude - flat) / (1.0 - flat), position);
            }
        };
        struct Device {
            std::array<Axis, 4> axes{};  // ABS_X, ABS_Y, ABS_RX, ABS_RY
            std::array<bool, 8> keys{};  // W A S D, Up Left Down Right
        };

        Axis* axis(const size_t device, const uint16_t code) {
            switch (code) {
                case ABS_X: return &this->devices[device].axes[0];
                case ABS_Y: return &this->devices[device].axes[1];
                case ABS_RX: return &this->devices[device].axes[2];
                case ABS_RY: return &this->devices[device].axes[3];
                default: return nullptr;
            }
        }

        static float clampPointer(const double value) {
            return static_cast<float>(std::clamp(value, -64.0, 64.0));
        }

        // The stick whose device deflects furthest, so a physical pad and the
        // virtual pad Steam Input derives from it count once.
        [[nodiscard]] std::array<double, 2> stick(const size_t first) const {
            std::array<double, 2> best{};
            double strongest = 0.0;
            for (const auto& device : this->devices) {
                const double x = device.axes[first].value, y = device.axes[first + 1].value;
                const double magnitude = x * x + y * y;
                if (magnitude > strongest) {
                    strongest = magnitude;
                    best = {x, y};
                }
            }
            return best;
        }

        [[nodiscard]] std::array<double, 2> keys(const size_t first) const {
            std::array<bool, 4> held{};
            for (const auto& device : this->devices)
                for (size_t i = 0; i < 4; ++i)
                    held[i] = held[i] || device.keys[first + i];
            // Forward is up the screen: W/Up give -1 on the vertical axis, as a stick does.
            return {static_cast<double>(held[3]) - static_cast<double>(held[1]),
                    static_cast<double>(held[2]) - static_cast<double>(held[0])};
        }

        // A consumer's interval: when it started, and the running totals then.
        struct Interval {
            const void* consumer{nullptr};
            bool used{false};
            uint64_t lastTake{0};
            std::optional<Seconds> started;
            std::array<double, 8> integral{};
            std::array<double, 2> pointer{};
        };

        // The consumer's interval; a new consumer replaces the one sampled longest ago.
        Interval& interval(const void* const consumer) {
            ++this->takes;
            Interval* oldest = &this->intervals.front();
            for (auto& entry : this->intervals) {
                if (entry.used && entry.consumer == consumer) {
                    entry.lastTake = this->takes;
                    return entry;
                }
                if (!entry.used || (oldest->used && entry.lastTake < oldest->lastTake))
                    oldest = &entry;
            }
            *oldest = Interval{.consumer = consumer, .used = true, .lastTake = this->takes};
            return *oldest;
        }

        void advance(const Seconds when) {
            if (this->latest && when > *this->latest) {
                const double step = when - *this->latest;
                const auto left = this->stick(0), right = this->stick(2);
                const auto wasd = this->keys(0), arrows = this->keys(4);
                const std::array<double, 8> state{left[0], left[1], right[0], right[1],
                                                  wasd[0], wasd[1], arrows[0], arrows[1]};
                for (size_t i = 0; i < state.size(); ++i)
                    this->integralTotal[i] += state[i] * step;
            }
            if (!this->latest || when > *this->latest)
                this->latest = when;
        }

        ls::FgCameraInput camera{ls::FgCameraInput::Off};
        ls::FgMovementInput movement{ls::FgMovementInput::Off};
        std::array<Device, maximumDevices> devices{};
        // Running totals since the mapping was configured: time-integrated
        // stick and key state, and mouse counts. Each consumer subtracts the
        // totals at the start of its interval.
        std::array<double, 8> integralTotal{};
        std::array<double, 2> pointerTotal{};
        std::array<Interval, maximumConsumers> intervals{};
        uint64_t takes{0};
        std::optional<Seconds> latest;
    };

    /// Reads the evdev devices a profile's MAKO FG input mapping needs, without
    /// grabbing them: the game keeps every event. It opens nothing while both
    /// mappings are off, and a device it cannot read simply leaves its control
    /// unreported.
    class FgInputMonitor {
    public:
        using Clock = std::chrono::steady_clock;

        static FgInputMonitor& shared() {
            static FgInputMonitor monitor;
            return monitor;
        }

        /// `background` false leaves scanning to scanOnce(), for tests.
        explicit FgInputMonitor(std::string directory = "/dev/input", const bool background = true)
            : directory(std::move(directory)), background(background) {}
        FgInputMonitor(const FgInputMonitor&) = delete;
        FgInputMonitor& operator=(const FgInputMonitor&) = delete;
        ~FgInputMonitor() {
            if (this->worker.joinable()) {
                this->worker.request_stop();
                this->wake.notify_all();
                this->worker.join();
            }
            const std::lock_guard lock(this->mutex);
            this->closeAll();
        }

        /// One summary since `consumer`'s previous call; each MAKO FG context is
        /// its own consumer. It only reads devices that are already open, so the
        /// presentation path never waits on a driver: a background thread finds
        /// and opens devices. Both mappings off returns an empty summary and
        /// releases every device.
        [[nodiscard]] backend::FrameInput sample(const ls::FgCameraInput camera,
                const ls::FgMovementInput movement, const void* const consumer = nullptr,
                const Clock::time_point now = Clock::now()) {
            std::unique_lock lock(this->mutex);
            if (camera == ls::FgCameraInput::Off && movement == ls::FgMovementInput::Off) {
                if (this->wanted != 0 || !this->open.empty())
                    this->closeAll();
                this->wanted = 0;
                this->accumulator.configure(camera, movement);
                return {};
            }
            if (camera != this->accumulator.cameraMapping() || movement != this->accumulator.movementMapping()) {
                this->closeAll();
                this->accumulator.configure(camera, movement);
            }
            const uint8_t kinds = ls::fgInputKindsNeeded(camera, movement);
            if (kinds != this->wanted) {
                this->wanted = kinds;
                this->wake.notify_all();
            }
            if (this->background && !this->worker.joinable())
                this->worker = std::jthread([this](const std::stop_token stop) { this->run(stop); });
            const double seconds = std::chrono::duration<double>(now.time_since_epoch()).count();
            this->drain(seconds);
            bool cameraReadable = false, movementReadable = false;
            for (const auto& device : this->open) {
                cameraReadable = cameraReadable || serves(device.kind, camera);
                movementReadable = movementReadable || serves(device.kind, movement);
            }
            return this->accumulator.take(seconds, cameraReadable, movementReadable, consumer);
        }

        /// One scan pass: open and classify only the device nodes not checked
        /// before (by name and inode), outside the lock, then hand matching
        /// devices to the present path. A node checked once is never reopened,
        /// whether it matched or not, until it is removed or recreated. A node
        /// that could not be opened was not checked and is tried on each pass.
        void scanOnce() {
            std::unique_lock lock(this->mutex);
            const uint8_t kinds = this->wanted;
            const uint64_t generation = this->generation;
            if (kinds == 0)
                return;
            const auto checked = this->known;
            lock.unlock();
            std::vector<Found> found;
            std::vector<std::pair<std::string, ino_t>> seen;
            if (DIR* folder = opendir(this->directory.c_str())) {
                while (const dirent* entry = readdir(folder)) {
                    if (std::strncmp(entry->d_name, "event", 5) != 0)
                        continue;
                    const std::string node = this->directory + "/" + entry->d_name;
                    struct stat info{};
                    if (::stat(node.c_str(), &info) != 0)
                        continue;
                    const auto previous = checked.find(node);
                    if (previous != checked.end() && previous->second == info.st_ino)
                        continue;
                    // A node that cannot be opened yet stays unchecked: udev grants a new device's access a moment
                    // after the node appears, so the next pass tries again. A refused open never reaches the driver.
                    const int descriptor = ::open(node.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
                    if (descriptor < 0)
                        continue;
                    seen.emplace_back(node, info.st_ino);
                    ++this->probes;
                    const uint8_t kind = classify(descriptor) & kinds;
                    if (!kind) {
                        ::close(descriptor);
                        continue;
                    }
                    int clock = CLOCK_MONOTONIC;
                    (void)ioctl(descriptor, EVIOCSCLOCKID, &clock);
                    Found device{descriptor, kind, node, {}};
                    if (kind & ls::fgInputPad) {
                        for (const uint16_t code : {ABS_X, ABS_Y, ABS_RX, ABS_RY}) {
                            input_absinfo axis{};
                            if (ioctl(descriptor, EVIOCGABS(code), &axis) == 0 && axis.maximum > axis.minimum)
                                device.ranges.push_back({code, axis.minimum, axis.maximum, axis.flat});
                        }
                    }
                    found.push_back(std::move(device));
                }
                closedir(folder);
            }
            lock.lock();
            if (generation != this->generation) {
                // The mapping changed during the pass; the next pass rechecks with the new one.
                lock.unlock();
                for (const auto& device : found)
                    ::close(device.descriptor);
                return;
            }
            for (const auto& [node, inode] : seen)
                this->known[node] = inode;
            std::vector<int> surplus;
            for (auto& device : found) {
                const bool present = std::any_of(this->open.begin(), this->open.end(),
                    [&](const Open& existing) { return existing.node == device.node; });
                if (present || this->open.size() >= FgInputAccumulator::maximumDevices) {
                    surplus.push_back(device.descriptor);
                    continue;
                }
                size_t slot = 0;
                while (std::any_of(this->open.begin(), this->open.end(),
                        [&](const Open& existing) { return existing.slot == slot; }))
                    ++slot;
                this->accumulator.forget(slot);
                for (const auto& range : device.ranges)
                    this->accumulator.axisRange(slot, static_cast<uint16_t>(range[0]), range[1], range[2], range[3]);
                this->open.push_back({device.descriptor, slot, device.kind, std::move(device.node)});
            }
            lock.unlock();
            for (const int descriptor : surplus)
                ::close(descriptor);
        }

        /// Device nodes opened to check them so far (tests).
        [[nodiscard]] size_t probeCount() const { return this->probes.load(); }

    private:
        struct Open {
            int descriptor{-1};
            size_t slot{0};
            uint8_t kind{0};
            std::string node;
        };
        /// A device the scanner opened for the present path to adopt.
        struct Found {
            int descriptor{-1};
            uint8_t kind{0};
            std::string node;
            std::vector<std::array<int, 4>> ranges;   // axis code, minimum, maximum, flat
        };

        static bool serves(const uint8_t kind, const ls::FgCameraInput camera) {
            return camera != ls::FgCameraInput::Off && (kind & ls::fgInputKindsNeeded(camera, ls::FgMovementInput::Off));
        }
        static bool serves(const uint8_t kind, const ls::FgMovementInput movement) {
            return movement != ls::FgMovementInput::Off && (kind & ls::fgInputKindsNeeded(ls::FgCameraInput::Off, movement));
        }

        template<size_t Bits>
        static bool bit(const std::array<unsigned long, Bits>& bits, const size_t index) {
            constexpr size_t width = sizeof(unsigned long) * 8;
            return index / width < Bits && (bits[index / width] >> (index % width)) & 1UL;
        }

        static uint8_t classify(const int descriptor) {
            constexpr size_t width = sizeof(unsigned long) * 8;
            std::array<unsigned long, (EV_MAX + width) / width> events{};
            std::array<unsigned long, (KEY_MAX + width) / width> keys{};
            std::array<unsigned long, (ABS_MAX + width) / width> axes{};
            std::array<unsigned long, (REL_MAX + width) / width> relative{};
            if (ioctl(descriptor, EVIOCGBIT(0, sizeof events), events.data()) < 0)
                return 0;
            if (bit(events, EV_KEY)) (void)ioctl(descriptor, EVIOCGBIT(EV_KEY, sizeof keys), keys.data());
            if (bit(events, EV_ABS)) (void)ioctl(descriptor, EVIOCGBIT(EV_ABS, sizeof axes), axes.data());
            if (bit(events, EV_REL)) (void)ioctl(descriptor, EVIOCGBIT(EV_REL, sizeof relative), relative.data());
            // The capabilities shared with the Qt app's readability check.
            return ls::fgInputDeviceKind([&](const unsigned type, const unsigned code) {
                return type == EV_KEY ? bit(keys, code) : type == EV_ABS ? bit(axes, code) : bit(relative, code);
            });
        }

        void run(const std::stop_token stop) {
            while (!stop.stop_requested()) {
                this->scanOnce();
                std::unique_lock lock(this->mutex);
                // A new mapping wakes the scanner at once; otherwise it looks for added devices once a second.
                const uint8_t kinds = this->wanted;
                this->wake.wait_for(lock, stop, std::chrono::seconds(1),
                    [&] { return this->wanted != kinds && this->wanted != 0; });
            }
        }

        void drain(const double now) {
            std::array<input_event, 64> events{};
            for (auto device = this->open.begin(); device != this->open.end();) {
                bool lost = false;
                for (;;) {
                    const ssize_t got = ::read(device->descriptor, events.data(), sizeof events);
                    if (got < 0) {
                        lost = errno != EAGAIN && errno != EINTR;
                        break;
                    }
                    if (got == 0) {
                        lost = true;
                        break;
                    }
                    const size_t count = static_cast<size_t>(got) / sizeof(input_event);
                    for (size_t i = 0; i < count; ++i) {
                        const auto& value = events[i];
                        const double stamped = static_cast<double>(value.input_event_sec) +
                            1e-6 * static_cast<double>(value.input_event_usec);
                        // A device that kept its realtime clock still orders events within the interval.
                        const double when = std::abs(stamped - now) < 1.0 ? std::min(stamped, now) : now;
                        this->accumulator.event(device->slot, value, when);
                    }
                    if (count < events.size())
                        break;
                }
                if (lost) {
                    this->accumulator.forget(device->slot);
                    ::close(device->descriptor);
                    this->known.erase(device->node);   // a device that returns is checked again
                    device = this->open.erase(device);
                } else {
                    ++device;
                }
            }
        }

        void closeAll() {
            for (const auto& device : this->open) {
                this->accumulator.forget(device.slot);
                ::close(device.descriptor);
            }
            this->open.clear();
            this->known.clear();
            ++this->generation;
        }

        std::string directory;
        bool background;
        std::mutex mutex;
        std::condition_variable_any wake;
        FgInputAccumulator accumulator;
        std::vector<Open> open;
        std::map<std::string, ino_t> known;   // nodes already checked for this mapping, by inode
        uint8_t wanted{0};
        uint64_t generation{0};
        std::atomic<size_t> probes{0};
        std::jthread worker;   // last: stops before the members it uses are destroyed
    };

    /// The camera view flags every MAKO FG batch carries.
    [[nodiscard]] inline uint32_t cameraViewFlags(const ls::FgCameraView view) noexcept {
        uint32_t flags = backend::FrameInput::viewReported;
        if (view == ls::FgCameraView::FirstPerson)
            flags |= backend::FrameInput::firstPersonView;
        else if (view == ls::FgCameraView::Automatic)
            flags |= backend::FrameInput::automaticView;
        return flags;
    }

    /// Attaches the profile's mapped controls to the context's next MAKO FG
    /// batch. Both mappings off reads nothing and releases any open device.
    /// Mapped input is optional: if the monitor fails, for example when its
    /// scanning thread cannot start, the batch goes without it and frame
    /// generation continues.
    inline void attachMappedFrameInput(backend::Instance& instance, backend::Context& context,
            const ls::GameConf& profile) noexcept {
        const bool mako = profile.frame_generation_model == ls::FrameGenerationModel::MakoFg;
        const auto camera = mako ? profile.fg_camera_input : ls::FgCameraInput::Off;
        const auto movement = mako ? profile.fg_movement_input : ls::FgMovementInput::Off;
        backend::FrameInput input;
        try {
            input = FgInputMonitor::shared().sample(camera, movement, &context);
        } catch (const std::exception& error) {
            static std::atomic<bool> warned{false};
            if (!warned.exchange(true))
                std::cerr << "MAKO Renderer: fg-input unavailable; MAKO FG continues without mapped controls: "
                          << error.what() << '\n';
        }
        // The camera view travels with every MAKO FG batch, mapped controls or not.
        if (mako)
            input.flags |= cameraViewFlags(profile.fg_camera_view);
        // Report each change of mapping or readable devices once, so a playtest log shows what MAKO FG received.
        static std::atomic<uint32_t> reported{~0U};
        const uint32_t state = (static_cast<uint32_t>(camera) << 8) | (static_cast<uint32_t>(movement) << 4) |
            (input.flags & (backend::FrameInput::cameraMapped | backend::FrameInput::movementMapped));
        if (reported.exchange(state) != state && (camera != ls::FgCameraInput::Off || movement != ls::FgMovementInput::Off))
            std::cerr << "MAKO Renderer: fg-input camera=" << ls::fgCameraInputName(camera)
                      << " camera_readable=" << ((input.flags & backend::FrameInput::cameraMapped) != 0)
                      << " movement=" << ls::fgMovementInputName(movement)
                      << " movement_readable=" << ((input.flags & backend::FrameInput::movementMapped) != 0) << '\n';
        if (input.flags)
            instance.setFrameInput(context, input);
    }

}
