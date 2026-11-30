/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "x11_presentation_target.hpp"

#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <memory>
#include <thread>
#include <X11/Xlib.h>
#include <xcb/xcb.h>
#include <vulkan/vulkan_core.h>
#include <vulkan/vulkan_xcb.h>
#include <vulkan/vulkan_xlib.h>

using namespace mako::layer;

namespace {
    template<typename Function>
    bool symbol(void* library, Function& function, const char* name) {
        function = reinterpret_cast<Function>(dlsym(library, name));
        return function != nullptr;
    }

    template<typename T>
    using Reply = std::unique_ptr<T, decltype(&std::free)>;

    // A window nested deeper than any toolkit nests ends the walk instead of
    // following a malformed tree.
    constexpr int maximumAncestors = 64;

    // The application already maps these libraries for its surface, so the
    // handles only add references; they live for the process.
    struct XcbFunctions {
        decltype(&xcb_get_geometry) getGeometry{};
        decltype(&xcb_get_geometry_reply) geometryReply{};
        decltype(&xcb_query_tree) queryTree{};
        decltype(&xcb_query_tree_reply) treeReply{};
        bool ready{false};

        XcbFunctions() {
            void* const library = dlopen("libxcb.so.1", RTLD_NOW | RTLD_LOCAL);
            this->ready = library &&
                symbol(library, this->getGeometry, "xcb_get_geometry") &&
                symbol(library, this->geometryReply, "xcb_get_geometry_reply") &&
                symbol(library, this->queryTree, "xcb_query_tree") &&
                symbol(library, this->treeReply, "xcb_query_tree_reply");
        }
    };

    const XcbFunctions& xcbFunctions() {
        static const XcbFunctions functions;
        return functions;
    }

    // Present protocol values. libxcb-present supplies only the extension
    // handle and the request, so no Present headers are needed to build.
    constexpr uint16_t presentCompleteNotify = 1;
    constexpr uint32_t presentCompleteNotifyMask = 2;
    constexpr uint8_t presentCompleteKindPixmap = 0;
    constexpr uint8_t presentCompleteModeSkip = 3;
    // CompleteNotify byte offsets; libxcb inserts full_sequence at byte 32,
    // after the UST, so the event is 44 bytes.
    constexpr size_t presentEventTypeOffset = 8;
    constexpr size_t presentKindOffset = 10;
    constexpr size_t presentModeOffset = 11;
    constexpr size_t presentUstOffset = 24;
    // Completions are drained every frame, so one older than this, or one
    // in the future, uses another clock than steady_clock.
    constexpr auto completionClockTolerance = std::chrono::seconds(10);
    constexpr auto completionPollInterval = std::chrono::microseconds(250);

    struct XcbPresentFunctions {
        using SelectInput = xcb_void_cookie_t (*)(
            xcb_connection_t*, uint32_t, xcb_window_t, uint32_t);
        decltype(&xcb_generate_id) generateId{};
        decltype(&xcb_get_extension_data) extensionData{};
        decltype(&xcb_register_for_special_xge) registerSpecial{};
        decltype(&xcb_unregister_for_special_event) unregisterSpecial{};
        decltype(&xcb_poll_for_special_event) pollSpecial{};
        decltype(&xcb_request_check) requestCheck{};
        decltype(&xcb_connection_has_error) hasError{};
        xcb_extension_t* presentExtension{};
        SelectInput selectInputChecked{};
        bool ready{false};

        XcbPresentFunctions() {
            void* const xcb = dlopen("libxcb.so.1", RTLD_NOW | RTLD_LOCAL);
            void* const present = dlopen("libxcb-present.so.0", RTLD_NOW | RTLD_LOCAL);
            this->presentExtension = present
                ? static_cast<xcb_extension_t*>(dlsym(present, "xcb_present_id")) : nullptr;
            this->ready = xcb && present && this->presentExtension &&
                symbol(xcb, this->generateId, "xcb_generate_id") &&
                symbol(xcb, this->extensionData, "xcb_get_extension_data") &&
                symbol(xcb, this->registerSpecial, "xcb_register_for_special_xge") &&
                symbol(xcb, this->unregisterSpecial, "xcb_unregister_for_special_event") &&
                symbol(xcb, this->pollSpecial, "xcb_poll_for_special_event") &&
                symbol(xcb, this->requestCheck, "xcb_request_check") &&
                symbol(xcb, this->hasError, "xcb_connection_has_error") &&
                symbol(present, this->selectInputChecked, "xcb_present_select_input_checked");
        }
    };

    const XcbPresentFunctions& xcbPresentFunctions() {
        static const XcbPresentFunctions functions;
        return functions;
    }
}

X11PresentationTarget mako::layer::x11PresentationTarget(
        const VkXcbSurfaceCreateInfoKHR& info) noexcept {
    return {.connection = info.connection, .window = info.window};
}

X11PresentationTarget mako::layer::x11PresentationTarget(
        const VkXlibSurfaceCreateInfoKHR& info) noexcept {
    using GetXcbConnection = xcb_connection_t* (*)(Display*);
    static const GetXcbConnection getConnection = [] {
        GetXcbConnection function{};
        if (void* const library = dlopen("libX11-xcb.so.1", RTLD_NOW | RTLD_LOCAL))
            symbol(library, function, "XGetXCBConnection");
        return function;
    }();
    return {
        .connection = info.dpy && getConnection ? getConnection(info.dpy) : nullptr,
        .window = static_cast<uint32_t>(info.window),
    };
}

std::optional<X11WindowNesting> mako::layer::queryX11WindowNesting(
        const X11PresentationTarget& target) noexcept {
    const auto& xcb = xcbFunctions();
    if (!xcb.ready || !target.connection || target.window == XCB_WINDOW_NONE)
        return std::nullopt;
    const auto geometry = [&](const xcb_window_t window) {
        return Reply<xcb_get_geometry_reply_t>(xcb.geometryReply(target.connection,
            xcb.getGeometry(target.connection, window), nullptr), &std::free);
    };
    const auto own = geometry(target.window);
    if (!own)
        return std::nullopt;
    xcb_window_t window = target.window;
    for (int depth = 0; depth < maximumAncestors; ++depth) {
        const Reply<xcb_query_tree_reply_t> tree(xcb.treeReply(target.connection,
            xcb.queryTree(target.connection, window), nullptr), &std::free);
        if (!tree)
            return std::nullopt;
        if (tree->parent == tree->root || tree->parent == XCB_WINDOW_NONE) {
            const auto topLevel = window == target.window
                ? Reply<xcb_get_geometry_reply_t>(nullptr, &std::free)
                : geometry(window);
            if (window != target.window && !topLevel)
                return std::nullopt;
            const auto& top = topLevel ? *topLevel : *own;
            return X11WindowNesting{
                .width = own->width,
                .height = own->height,
                .topLevelWidth = top.width,
                .topLevelHeight = top.height,
            };
        }
        window = tree->parent;
    }
    return std::nullopt;
}

std::unique_ptr<X11PresentCompletionClock> X11PresentCompletionClock::create(
        const X11PresentationTarget& target) noexcept {
    const auto& xcb = xcbPresentFunctions();
    if (!xcb.ready || !target.connection || target.window == XCB_WINDOW_NONE ||
            xcb.hasError(target.connection))
        return nullptr;
    const auto* const extension = xcb.extensionData(target.connection, xcb.presentExtension);
    if (!extension || !extension->present)
        return nullptr;
    const uint32_t eventId = xcb.generateId(target.connection);
    // Register the private queue first, so no completion can reach the
    // application's event queue.
    auto* const queue = xcb.registerSpecial(
        target.connection, xcb.presentExtension, eventId, nullptr);
    if (!queue)
        return nullptr;
    if (auto* const error = xcb.requestCheck(target.connection, xcb.selectInputChecked(
            target.connection, eventId, target.window, presentCompleteNotifyMask))) {
        std::free(error);
        xcb.unregisterSpecial(target.connection, queue);
        return nullptr;
    }
    return std::unique_ptr<X11PresentCompletionClock>(new X11PresentCompletionClock(
        target.connection, target.window, eventId, queue));
}

X11PresentCompletionClock::X11PresentCompletionClock(xcb_connection_t* const connection,
        const uint32_t window, const uint32_t eventId, xcb_special_event* const queue) noexcept
    : connection(connection), window(window), eventId(eventId), queue(queue) {}

X11PresentCompletionClock::~X11PresentCompletionClock() {
    const auto& xcb = xcbPresentFunctions();
    // Checked: the window may already be gone, and an unchecked error would
    // reach the application's error handler. The round trip also delivers
    // every earlier completion to this queue before it is released.
    if (auto* const error = xcb.requestCheck(this->connection, xcb.selectInputChecked(
            this->connection, this->eventId, this->window, 0)))
        std::free(error);
    xcb.unregisterSpecial(this->connection, this->queue);
}

std::optional<X11PresentCompletionClock::TimePoint> X11PresentCompletionClock::popEvent() noexcept {
    const auto& xcb = xcbPresentFunctions();
    const std::unique_ptr<xcb_generic_event_t, decltype(&std::free)> event(
        xcb.pollSpecial(this->connection, this->queue), &std::free);
    if (!event)
        return std::nullopt;
    const auto* const bytes = reinterpret_cast<const unsigned char*>(event.get());
    uint16_t eventType{};
    uint64_t ust{};
    std::memcpy(&eventType, bytes + presentEventTypeOffset, sizeof(eventType));
    std::memcpy(&ust, bytes + presentUstOffset, sizeof(ust));
    if (eventType != presentCompleteNotify ||
            bytes[presentKindOffset] != presentCompleteKindPixmap ||
            bytes[presentModeOffset] == presentCompleteModeSkip || ust == 0)
        return TimePoint{};
    const TimePoint shown{std::chrono::duration_cast<Clock::duration>(
        std::chrono::microseconds(ust))};
    const auto now = Clock::now();
    if (shown > now + completionClockTolerance || shown + completionClockTolerance < now) {
        this->clockDomainValid = false;
        return TimePoint{};
    }
    if (!this->latest || shown > *this->latest)
        this->latest = shown;
    return shown;
}

void X11PresentCompletionClock::drain() noexcept {
    while (this->popEvent()) {}
}

std::optional<X11PresentCompletionClock::TimePoint> X11PresentCompletionClock::waitForCompletionAfter(
        const TimePoint after, const TimePoint deadline) noexcept {
    while (this->clockDomainValid) {
        while (const auto shown = this->popEvent())
            if (*shown > after)
                return shown;
        if (Clock::now() >= deadline)
            return std::nullopt;
        std::this_thread::sleep_for(completionPollInterval);
    }
    return std::nullopt;
}
