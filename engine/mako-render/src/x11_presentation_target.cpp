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

namespace {
    // RandR protocol layouts. libxcb-randr supplies the requests and list
    // accessors; the portable build has no RandR headers, so the fixed
    // protocol shapes are declared here.
    struct RandrCookie {
        unsigned int sequence;
    };
    struct RandrScreenResourcesReply {
        uint8_t responseType;
        uint8_t pad0;
        uint16_t sequence;
        uint32_t length;
        uint32_t timestamp;
        uint32_t configTimestamp;
        uint16_t crtcCount;
        uint16_t outputCount;
        uint16_t modeCount;
        uint16_t namesLength;
        uint8_t pad1[8];
    };
    static_assert(sizeof(RandrScreenResourcesReply) == 32);
    struct RandrModeInfo {
        uint32_t id;
        uint16_t width;
        uint16_t height;
        uint32_t dotClock;
        uint16_t hsyncStart;
        uint16_t hsyncEnd;
        uint16_t htotal;
        uint16_t hskew;
        uint16_t vsyncStart;
        uint16_t vsyncEnd;
        uint16_t vtotal;
        uint16_t nameLength;
        uint32_t modeFlags;
    };
    static_assert(sizeof(RandrModeInfo) == 32);
    struct RandrCrtcInfoReply {
        uint8_t responseType;
        uint8_t status;
        uint16_t sequence;
        uint32_t length;
        uint32_t timestamp;
        int16_t x;
        int16_t y;
        uint16_t width;
        uint16_t height;
        uint32_t mode;
        uint16_t rotation;
        uint16_t rotations;
        uint16_t outputCount;
        uint16_t possibleOutputCount;
    };
    static_assert(sizeof(RandrCrtcInfoReply) == 32);

    struct XcbRandrFunctions {
        using ResourcesRequest = RandrCookie (*)(xcb_connection_t*, xcb_window_t);
        using ResourcesReply = RandrScreenResourcesReply* (*)(
            xcb_connection_t*, RandrCookie, xcb_generic_error_t**);
        using Crtcs = uint32_t* (*)(const RandrScreenResourcesReply*);
        using Modes = RandrModeInfo* (*)(const RandrScreenResourcesReply*);
        using Count = int (*)(const RandrScreenResourcesReply*);
        using CrtcRequest = RandrCookie (*)(xcb_connection_t*, uint32_t, uint32_t);
        using CrtcReply = RandrCrtcInfoReply* (*)(
            xcb_connection_t*, RandrCookie, xcb_generic_error_t**);
        decltype(&xcb_get_extension_data) extensionData{};
        decltype(&xcb_get_geometry) getGeometry{};
        decltype(&xcb_get_geometry_reply) geometryReply{};
        decltype(&xcb_translate_coordinates) translate{};
        decltype(&xcb_translate_coordinates_reply) translateReply{};
        decltype(&xcb_connection_has_error) hasError{};
        xcb_extension_t* randrExtension{};
        ResourcesRequest resources{};
        ResourcesReply resourcesReply{};
        Crtcs crtcs{};
        Count crtcCount{};
        Modes modes{};
        Count modeCount{};
        CrtcRequest crtcInfo{};
        CrtcReply crtcInfoReply{};
        bool ready{false};

        XcbRandrFunctions() {
            void* const xcb = dlopen("libxcb.so.1", RTLD_NOW | RTLD_LOCAL);
            void* const randr = dlopen("libxcb-randr.so.0", RTLD_NOW | RTLD_LOCAL);
            this->randrExtension = randr
                ? static_cast<xcb_extension_t*>(dlsym(randr, "xcb_randr_id")) : nullptr;
            this->ready = xcb && randr && this->randrExtension &&
                symbol(xcb, this->extensionData, "xcb_get_extension_data") &&
                symbol(xcb, this->getGeometry, "xcb_get_geometry") &&
                symbol(xcb, this->geometryReply, "xcb_get_geometry_reply") &&
                symbol(xcb, this->translate, "xcb_translate_coordinates") &&
                symbol(xcb, this->translateReply, "xcb_translate_coordinates_reply") &&
                symbol(xcb, this->hasError, "xcb_connection_has_error") &&
                symbol(randr, this->resources, "xcb_randr_get_screen_resources_current") &&
                symbol(randr, this->resourcesReply, "xcb_randr_get_screen_resources_current_reply") &&
                symbol(randr, this->crtcs, "xcb_randr_get_screen_resources_current_crtcs") &&
                symbol(randr, this->crtcCount, "xcb_randr_get_screen_resources_current_crtcs_length") &&
                symbol(randr, this->modes, "xcb_randr_get_screen_resources_current_modes") &&
                symbol(randr, this->modeCount, "xcb_randr_get_screen_resources_current_modes_length") &&
                symbol(randr, this->crtcInfo, "xcb_randr_get_crtc_info") &&
                symbol(randr, this->crtcInfoReply, "xcb_randr_get_crtc_info_reply");
        }
    };

    const XcbRandrFunctions& xcbRandrFunctions() {
        static const XcbRandrFunctions functions;
        return functions;
    }
}

std::optional<double> mako::layer::queryX11RefreshHz(
        const X11PresentationTarget& target) noexcept {
    const auto& xcb = xcbRandrFunctions();
    if (!xcb.ready || !target.connection || target.window == XCB_WINDOW_NONE ||
            xcb.hasError(target.connection))
        return std::nullopt;
    // A request to an absent extension would close the application's
    // connection, so check RandR first.
    const auto* const extension = xcb.extensionData(target.connection, xcb.randrExtension);
    if (!extension || !extension->present)
        return std::nullopt;
    const Reply<xcb_get_geometry_reply_t> geometry(xcb.geometryReply(target.connection,
        xcb.getGeometry(target.connection, target.window), nullptr), &std::free);
    if (!geometry)
        return std::nullopt;
    const Reply<xcb_translate_coordinates_reply_t> origin(xcb.translateReply(target.connection,
        xcb.translate(target.connection, target.window, geometry->root, 0, 0), nullptr),
        &std::free);
    if (!origin)
        return std::nullopt;
    const int64_t centerX = int64_t{origin->dst_x} + geometry->width / 2;
    const int64_t centerY = int64_t{origin->dst_y} + geometry->height / 2;
    const Reply<RandrScreenResourcesReply> resources(xcb.resourcesReply(target.connection,
        xcb.resources(target.connection, geometry->root), nullptr), &std::free);
    if (!resources)
        return std::nullopt;
    const uint32_t* const crtcs = xcb.crtcs(resources.get());
    const RandrModeInfo* const modes = xcb.modes(resources.get());
    const int crtcCount = xcb.crtcCount(resources.get());
    const int modeCount = xcb.modeCount(resources.get());
    for (int index = 0; crtcs && index < crtcCount; ++index) {
        const Reply<RandrCrtcInfoReply> crtc(xcb.crtcInfoReply(target.connection,
            xcb.crtcInfo(target.connection, crtcs[index], resources->configTimestamp), nullptr),
            &std::free);
        if (!crtc || crtc->status != 0 || crtc->mode == 0 ||
                centerX < crtc->x || centerX >= int64_t{crtc->x} + crtc->width ||
                centerY < crtc->y || centerY >= int64_t{crtc->y} + crtc->height)
            continue;
        for (int mode = 0; modes && mode < modeCount; ++mode) {
            if (modes[mode].id != crtc->mode)
                continue;
            const double refresh = x11ModeRefreshHz(modes[mode].dotClock, modes[mode].htotal,
                modes[mode].vtotal, modes[mode].modeFlags);
            return refresh > 0.0 ? std::optional<double>(refresh) : std::nullopt;
        }
        return std::nullopt;
    }
    return std::nullopt;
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
    if (!this->latest || shown > *this->latest) {
        this->limiter.observe(shown);
        this->latest = shown;
    }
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
