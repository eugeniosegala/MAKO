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
    /// libxcb or the server cannot answer. Call at swapchain creation, never
    /// during presentation.
    [[nodiscard]] std::optional<X11WindowNesting> queryX11WindowNesting(
        const X11PresentationTarget& target) noexcept;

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
        bool clockDomainValid{true};
    };

}
