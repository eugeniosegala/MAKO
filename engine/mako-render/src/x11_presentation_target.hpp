/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>

struct xcb_connection_t;
struct xcb_special_event;
struct VkXcbSurfaceCreateInfoKHR;
struct VkXlibSurfaceCreateInfoKHR;

namespace mako::layer {

    /// The X11 window an Xcb or Xlib surface presents to, on the
    /// application's own connection.
    struct X11PresentationTarget {
        xcb_connection_t* connection{nullptr};
        uint32_t window{0};
    };

    /// Sizes of a presentation window and of its top-level ancestor, the
    /// root window's child that contains it.
    struct X11WindowNesting {
        uint32_t width{0};
        uint32_t height{0};
        uint32_t topLevelWidth{0};
        uint32_t topLevelHeight{0};
    };

    [[nodiscard]] X11PresentationTarget x11PresentationTarget(
        const VkXcbSurfaceCreateInfoKHR& info) noexcept;
    /// An Xlib display yields no connection when libX11-xcb is unavailable.
    [[nodiscard]] X11PresentationTarget x11PresentationTarget(
        const VkXlibSurfaceCreateInfoKHR& info) noexcept;

    /// Read the window's size and its top-level ancestor's with a bounded
    /// number of round trips on the application's connection. Empty when
    /// libxcb or the server cannot answer. Only for surface negotiation
    /// and swapchain creation, never during presentation.
    [[nodiscard]] std::optional<X11WindowNesting> queryX11WindowNesting(
        const X11PresentationTarget& target) noexcept;

    /// A RandR mode's refresh rate in Hz: its pixel clock over its total
    /// size, counting a doubled scan twice and an interlaced mode per field.
    /// Zero for a mode without timing.
    [[nodiscard]] inline double x11ModeRefreshHz(const uint32_t dotClock, const uint16_t htotal,
            const uint16_t vtotal, const uint32_t modeFlags) noexcept {
        constexpr uint32_t interlace = 16;
        constexpr uint32_t doubleScan = 32;
        double lines = static_cast<double>(vtotal);
        if (modeFlags & doubleScan)
            lines *= 2.0;
        if (modeFlags & interlace)
            lines /= 2.0;
        if (dotClock == 0 || htotal == 0 || lines <= 0.0)
            return 0.0;
        return static_cast<double>(dotClock) / (static_cast<double>(htotal) * lines);
    }

    /// The refresh rate of the display under the window's center, read from
    /// RandR with a few round trips on the application's connection. Empty
    /// without libxcb-randr, RandR 1.3 or an active display under the window.
    /// Call at swapchain creation, never during presentation.
    [[nodiscard]] std::optional<double> queryX11RefreshHz(
        const X11PresentationTarget& target) noexcept;

    /// Gamescope exposes only a limiter bit to an ordinary X11 FIFO. While
    /// it is set, look for a repeated whole-vblank interval in the window's
    /// own completions. A missed vblank must not become a new, slower limit.
    class X11LimiterCadence {
    public:
        using TimePoint = std::chrono::steady_clock::time_point;

        void monitor(uint32_t refresh) noexcept {
            if (refresh > 1000)
                refresh = 0;
            if (refresh != refreshHz) {
                *this = {};
                refreshHz = refresh;
            }
        }
        void observe(TimePoint shown) noexcept {
            if (!refreshHz || shown <= previous)
                return;
            const auto elapsed = shown - previous;
            previous = shown;
            if (elapsed > std::chrono::milliseconds(250)) {
                samples = 0;
                limit.reset();
                return;
            }
            // Express the interval in millionths of one refresh. Allow
            // delivery jitter of 0.15 refresh around an integral step.
            constexpr int64_t unit = 1'000'000;
            constexpr int64_t tolerance = 150'000;
            const auto ticks = std::chrono::duration_cast<std::chrono::microseconds>(
                elapsed).count() * refreshHz;
            const auto multiple = static_cast<uint32_t>((ticks + unit / 2) / unit);
            const auto rounded = multiple * unit;
            if (!multiple || ticks < rounded - tolerance || ticks > rounded + tolerance) {
                samples = 0;
                return;
            }
            if (!samples || multiple < shortest) {
                shortest = multiple;
                matches = 0;
            }
            matches += multiple == shortest;
            // Require four occurrences of the fastest step in twelve
            // completions. Sparse real-only turns may take several steps.
            if (++samples == 12) {
                if (matches >= 4) {
                    confirmedAt = shown;
                    if (shortest > 1)
                        limit = (refreshHz + shortest / 2) / shortest;
                    else
                        limit.reset();
                }
                samples = 0;
            }
        }
        [[nodiscard]] std::optional<uint32_t> fps(TimePoint now) const noexcept {
            return limit && now - confirmedAt < std::chrono::seconds(2) ? limit : std::nullopt;
        }

    private:
        TimePoint previous{};
        TimePoint confirmedAt{};
        uint32_t refreshHz{}, samples{}, shortest{}, matches{};
        std::optional<uint32_t> limit;
    };

    /// Display times of the presents on one X11 window, read from X Present
    /// CompleteNotify events through a private event context on the
    /// application's connection. The WSI keeps its own context, so this one
    /// only observes, and its events never reach the application's queue.
    class X11PresentCompletionClock {
    public:
        using Clock = std::chrono::steady_clock;
        using TimePoint = Clock::time_point;

        /// Selects input with one checked round trip: call at swapchain
        /// creation, never during presentation. Null without libxcb-present,
        /// the Present extension or a valid window.
        [[nodiscard]] static std::unique_ptr<X11PresentCompletionClock> create(
            const X11PresentationTarget& target) noexcept;
        ~X11PresentCompletionClock();
        X11PresentCompletionClock(const X11PresentCompletionClock&) = delete;
        X11PresentCompletionClock& operator=(const X11PresentCompletionClock&) = delete;

        /// Discards completions already received, without blocking.
        void drain() noexcept;
        /// The display time of the first present shown after `after`,
        /// polling the private queue until `deadline`.
        [[nodiscard]] std::optional<TimePoint> waitForCompletionAfter(
            TimePoint after, TimePoint deadline) noexcept;
        /// False once a completion time proved not to use the steady clock.
        [[nodiscard]] bool usable() const noexcept { return this->clockDomainValid; }
        /// The latest display time received, which fixes the vblank phase.
        [[nodiscard]] std::optional<TimePoint> latestShown() const noexcept { return this->latest; }
        [[nodiscard]] std::optional<uint32_t> limiterFps(uint32_t refresh, TimePoint now) noexcept {
            this->limiter.monitor(refresh);
            return this->limiter.fps(now);
        }

    private:
        X11PresentCompletionClock(xcb_connection_t* connection, uint32_t window,
            uint32_t eventId, xcb_special_event* queue) noexcept;
        /// Pops one queued event: empty when none is queued, otherwise its
        /// display time, or the epoch for events that show nothing.
        [[nodiscard]] std::optional<TimePoint> popEvent() noexcept;

        xcb_connection_t* connection;
        uint32_t window;
        uint32_t eventId;
        xcb_special_event* queue;
        std::optional<TimePoint> latest;
        X11LimiterCadence limiter;
        bool clockDomainValid{true};
    };

}
