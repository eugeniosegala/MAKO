/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "gamescope_scaling_surface.hpp"
#include "spatial_scaling_policy.hpp"
#include "presentation_policy.hpp"
#include "present_diagnostics.hpp"
#include "swapchain/create_policy.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <iostream>
#include <mutex>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <system_error>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <utility>
#include <X11/Xlib.h>
#include <xcb/xcb.h>
#include <vulkan/vulkan_xcb.h>
#include <vulkan/vulkan_xlib.h>
#include <vulkan/vulkan_wayland.h>

// Public libwayland ABI declarations, kept private to this optional adapter.
// Resolving the client at runtime preserves the existing non-Wayland launch
// and package dependency boundary. No Wayland development package is needed.
struct wl_proxy;
struct wl_event_queue;
struct wl_message;
struct wl_interface {
    const char* name;
    int version;
    int method_count;
    const wl_message* methods;
    int event_count;
    const wl_message* events;
};
struct wl_message {
    const char* name;
    const char* signature;
    const wl_interface** types;
};
union wl_argument {
    int32_t i;
    uint32_t u;
    const char* s;
    void* o;
};

using namespace mako::layer;

namespace {
    template<typename Function>
    bool symbol(void* library, Function& function, const char* name) {
        function = reinterpret_cast<Function>(dlsym(library, name));
        return function != nullptr;
    }

    template<typename T>
    using Reply = std::unique_ptr<T, decltype(&std::free)>;

    constexpr uint32_t destroyFlag = 1;
    constexpr auto discoveryTimeout = std::chrono::milliseconds(500);

    constexpr std::array<VkSurfaceFormatKHR, 3> hdrFormats{{
        {VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_COLOR_SPACE_HDR10_ST2084_EXT},
        {VK_FORMAT_A2R10G10B10_UNORM_PACK32, VK_COLOR_SPACE_HDR10_ST2084_EXT},
        {VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT},
    }};

    std::optional<std::vector<VkSurfaceFormatKHR>> enumerateFormats(
            VkPhysicalDevice physicalDevice, VkSurfaceKHR surface,
            PFN_vkGetPhysicalDeviceSurfaceFormatsKHR lowerFormats) {
        if (!lowerFormats)
            return std::nullopt;
        for (uint32_t attempt = 0; attempt < 3; ++attempt) {
            uint32_t count{};
            if (lowerFormats(physicalDevice, surface, &count, nullptr) != VK_SUCCESS ||
                    count == 0 || count > 256)
                return std::nullopt;
            std::vector<VkSurfaceFormatKHR> formats(count);
            const auto result = lowerFormats(physicalDevice, surface, &count, formats.data());
            if (result == VK_SUCCESS && count <= formats.size()) {
                formats.resize(count);
                return formats;
            }
            if (result != VK_INCOMPLETE)
                return std::nullopt;
        }
        return std::nullopt;
    }

    bool supportsHdrStorage(const std::vector<VkSurfaceFormatKHR>& formats,
            const VkFormat format) {
        return std::ranges::any_of(formats, [format](const auto& item) {
            return (item.format == format || item.format == VK_FORMAT_UNDEFINED) &&
                item.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        });
    }
}

struct GamescopeScalingSurface::Impl {
    mutable std::mutex mutex;
    void* waylandLibrary{};
    void* xcbLibrary{};
    void* xlibLibrary{};
    wl_display* display{};
    wl_event_queue* queue{};
    wl_proxy* registry{};
    wl_proxy* compositor{};
    wl_proxy* factory{};
    uint32_t factoryVersion{1};
    bool ready{};
    bool allowHdr{};
    HdrOutputQuery rootHdrOutput;
    pid_t peerPid{};
    std::thread eventReader;
    std::atomic<bool> stopReader{};
    std::atomic<int> readerError{};
    int readerWake{-1};

    wl_display* (*displayConnect)(const char*){};
    void (*displayDisconnect)(wl_display*){};
    int (*displayGetFd)(wl_display*){};
    int (*displayFlush)(wl_display*){};
    int (*displayGetError)(wl_display*){};
    wl_event_queue* (*createQueue)(wl_display*){};
    void (*destroyQueue)(wl_event_queue*){};
    int (*dispatchPending)(wl_display*, wl_event_queue*){};
    int (*prepareRead)(wl_display*, wl_event_queue*){};
    int (*readEvents)(wl_display*){};
    void (*cancelRead)(wl_display*){};
    wl_proxy* (*marshalConstructor)(wl_proxy*, uint32_t, wl_argument*,
        const wl_interface*, uint32_t){};
    void (*marshalRequest)(wl_proxy*, uint32_t, wl_argument*){};
    int (*addListener)(wl_proxy*, void (**)(void), void*){};
    void (*setQueue)(wl_proxy*, wl_event_queue*){};
    void (*destroyProxy)(wl_proxy*){};

    decltype(&xcb_get_geometry) getGeometry{};
    decltype(&xcb_get_geometry_reply) geometryReply{};
    decltype(&xcb_intern_atom) internAtom{};
    decltype(&xcb_intern_atom_reply) atomReply{};
    decltype(&xcb_get_property) getProperty{};
    decltype(&xcb_get_property_reply) propertyReply{};
    decltype(&xcb_get_property_value) propertyValue{};
    xcb_connection_t* (*getXcbConnection)(Display*){};

    const wl_interface* registryInterface{};
    const wl_interface* compositorInterface{};
    const wl_interface* surfaceInterface{};
    const wl_interface* callbackInterface{};

    // Minimal wire subset of Gamescope's MIT-licensed swapchain protocol;
    // engine/gamescope-compatibility.json owns its revision. Association and
    // create-time swapchain feedback are used. Ordered delivery annotates every
    // commit with FIFO and its own timestamp. HDR uses only colour feedback
    // and metadata; the limiter interface remains unused.
    // V2 is explicitly negotiated and opted into by its constructor; all
    // legacy events remain declared for compositors advertising version one.
    // See THIRD_PARTY_NOTICES.md.
    std::array<const wl_interface*, 2> createTypes{};
    std::array<wl_message, 3> factoryRequests{{
        {"destroy", "", nullptr}, {"create_swapchain", "on", createTypes.data()},
        {"create_swapchain_with_timing", "2on", createTypes.data()},
    }};
    std::array<wl_message, 7> contentRequests{{
        {"destroy", "", nullptr},
        {"override_window_content", "uu", nullptr},
        {"swapchain_feedback", "uuuuuus", nullptr},
        {"set_present_mode", "u", nullptr},
        {"set_hdr_metadata", "uuuuuuuuuuuu", nullptr},
        {"set_present_time", "uuu", nullptr},
        {"set_present_timing", "2uuuuu", nullptr},
    }};
    std::array<wl_message, 5> contentEvents{{
        {"past_present_timing", "uuuuuuuuu", nullptr},
        {"refresh_cycle", "uu", nullptr}, {"retired", "", nullptr},
        {"present_timing", "2uuuuuuuu", nullptr},
        {"timing_properties", "2uuuu", nullptr},
    }};
    wl_interface factoryInterface{
        "gamescope_swapchain_factory_v2", 2, 3, factoryRequests.data(), 0, nullptr,
    };
    wl_interface contentInterface{
        "gamescope_swapchain", 2, 7, contentRequests.data(), 5, contentEvents.data(),
    };

    struct Surface;
    struct Content {
        Impl* owner{};
        // The surface that owns this swapchain; it outlives its contents.
        Surface* surfaceState{};
        wl_proxy* proxy{};
        bool retired{};
        bool hdr{};
        std::optional<std::array<uint32_t, 12>> hdrMetadata;
        bool failureLogged{};
        std::optional<VkExtent2D> applicationExtent;
        VkResult acquisitionResult{VK_SUCCESS};
        uint32_t refreshHz{};
        uint64_t presentId{};
        uint32_t timingVersion{1};
        OrderedPresentTimeline presentTimeline;
        std::optional<VkPresentModeKHR> compositorPresentMode;
        std::unique_ptr<present_diagnostics::BridgePresentTiming> timing;
        uint64_t diagnosticId{};
        uint64_t refreshCycleNs{};
        uint64_t refreshIntervalNs{};
        bool limiterIgnoredLogged{};
        ~Content() {
            if (owner)
                owner->release(proxy);
        }
    };
    struct Surface {
        Impl* owner{};
        wl_proxy* surface{};
        // Gamescope 3.16 sends refresh_cycle only when the surface's cycle
        // changes, never to a swapchain created later on the same surface.
        uint64_t legacyRefreshCycleNs{};
        VkInstance instance{VK_NULL_HANDLE};
        PFN_vkGetInstanceProcAddr next{};
        Display* xlibDisplay{};
        uint32_t server{};
        uint32_t window{};
        bool hdrOutput{};
        bool formatPolicyLogged{};
        bool failureLogged{};
        std::optional<VkExtent2D> queriedExtent;
        uint64_t extentQueryGeneration{};
        xcb_connection_t* connection{};
        std::unordered_map<VkSwapchainKHR, std::unique_ptr<Content>> contents;
        ~Surface() {
            if (owner)
                owner->release(*this);
        }
    };
    std::unordered_map<VkSurfaceKHR, std::unique_ptr<Surface>> surfaces;

    VkResult failure(Surface& state, Content* content, VkSurfaceKHR surface,
            VkSwapchainKHR swapchain, VkResult result, const char* reason,
            const char* boundary, int systemError = 0) const {
        auto& logged = content ? content->failureLogged : state.failureLogged;
        if (!logged && present_diagnostics::enabled()) {
            logged = true;
            std::cerr << "MAKO Renderer: spatial scaling surface bridge: "
                      << "operation=bridge-failure; pid=" << getpid()
                      << "; bridge=" << (content ? content->diagnosticId : 0)
                      << "; surface=" << surface << "; swapchain=" << swapchain
                      << "; xwayland_server=" << state.server << "; window=" << state.window
                      << "; boundary=" << boundary << "; reason=" << reason
                      << "; result=" << result << "; errno=" << systemError
                      << "; display_error=" << displayGetError(display) << '\n';
        }
        return result;
    }

    VkResult dispatch(Surface& state, Content* content, VkSurfaceKHR surface,
            VkSwapchainKHR swapchain, const char* boundary) {
        const auto dispatched = dispatchPending(display, queue);
        const auto systemError = dispatched < 0 ? errno : 0;
        const int readError = readerError.load();
        if (readError || dispatched < 0 || displayGetError(display) != 0)
            return failure(state, content, surface, swapchain, VK_ERROR_SURFACE_LOST_KHR,
                "connection-lost", boundary, readError ? readError : systemError);
        if (content && content->retired)
            return failure(state, content, surface, swapchain, VK_ERROR_OUT_OF_DATE_KHR,
                "association-retired", boundary);
        return VK_SUCCESS;
    }

    void wakeReader() const {
        if (readerWake < 0)
            return;
        const uint64_t wake = 1;
        while (write(readerWake, &wake, sizeof(wake)) < 0 && errno == EINTR) {}
    }

    int flush() {
        const int result = displayFlush(display);
        const int error = errno;
        // A queued write must still progress if the application stops presenting.
        if (result < 0 && error == EAGAIN)
            wakeReader();
        errno = error;
        return result;
    }

    void readFeedback() {
        while (!stopReader.load()) {
            {
                const std::lock_guard lock(mutex);
                const int dispatched = dispatchPending(display, queue);
                const int dispatchError = dispatched < 0 ? errno : 0;
                const int connectionError = displayGetError(display);
                if (dispatched < 0 || connectionError) {
                    readerError.store(connectionError ? connectionError : (dispatchError ? dispatchError : EIO));
                    return;
                }
                // Mesa can read into this queue between dispatch and prepare.
                if (prepareRead(display, queue) != 0)
                    continue;
            }
            // Never hold the surface lock across poll/read_events: Wayland's
            // shared-reader handshake can wait for a concurrent driver reader.
            const int flushed = displayFlush(display);
            const bool writeBlocked = flushed < 0 && errno == EAGAIN;
            if (flushed < 0 && !writeBlocked) {
                readerError.store(errno ? errno : EIO);
                cancelRead(display);
                return;
            }
            pollfd fds[]{
                {displayGetFd(display), static_cast<short>(POLLIN | (writeBlocked ? POLLOUT : 0)), 0},
                {readerWake, POLLIN, 0},
            };
            const int result = poll(fds, 2, -1);
            const int error = errno;
            if (result < 0 || stopReader.load() ||
                    (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL))) {
                cancelRead(display);
                if (stopReader.load())
                    return;
                if (result < 0 && error == EINTR)
                    continue;
                readerError.store(result < 0 ? error : EPIPE);
                return;
            }
            if (fds[1].revents & POLLIN) {
                uint64_t wake{};
                while (read(readerWake, &wake, sizeof(wake)) < 0 && errno == EINTR) {}
            }
            if (fds[0].revents & POLLIN) {
                if (readEvents(display) < 0) {
                    readerError.store(errno ? errno : EIO);
                    return;
                }
            } else {
                cancelRead(display);
            }
        }
    }

    bool startReader() {
        readerWake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        if (readerWake < 0)
            return false;
        try {
            eventReader = std::thread([this] { readFeedback(); });
        } catch (const std::system_error&) {
            close(readerWake);
            readerWake = -1;
            return false;
        }
        return true;
    }

    std::optional<VkExtent2D> windowExtent(const Surface& state) const {
        Reply<xcb_get_geometry_reply_t> geometry(geometryReply(state.connection,
            getGeometry(state.connection, state.window), nullptr), &std::free);
        if (!geometry)
            return std::nullopt;
        return VkExtent2D{geometry->width, geometry->height};
    }

    void observeWindowExtent(Surface& state, const VkSurfaceKHR surface,
            const VkExtent2D extent, const char* boundary) {
        for (auto& [swapchain, content] : state.contents) {
            if (!content->applicationExtent || content->acquisitionResult != VK_SUCCESS ||
                    sameExtent(*content->applicationExtent, extent))
                continue;
            // A private variable-extent Wayland swapchain never learns that
            // its associated X11 window resized. Preserve the native WSI
            // invalidation until the application replaces this swapchain.
            content->acquisitionResult = VK_ERROR_OUT_OF_DATE_KHR;
            if (present_diagnostics::enabled()) {
                std::cerr << "MAKO Renderer: spatial scaling window extent: "
                          << "operation=swapchain-out-of-date; pid=" << getpid()
                          << "; surface=" << surface
                          << "; swapchain=" << swapchain
                          << "; window=" << state.window
                          << "; application=" << content->applicationExtent->width
                          << 'x' << content->applicationExtent->height
                          << "; current=" << extent.width << 'x' << extent.height
                          << "; boundary=" << boundary
                          << "; action=requery-before-application-acquire\n";
            }
        }
    }

    wl_proxy* marshal(wl_proxy* proxy, uint32_t opcode,
            const wl_interface* interface, uint32_t version,
            uint32_t flags, wl_argument* arguments) {
        if (interface)
            return marshalConstructor(proxy, opcode, arguments, interface, version);
        marshalRequest(proxy, opcode, arguments);
        if (flags & destroyFlag)
            destroyProxy(proxy);
        return nullptr;
    }

    void release(wl_proxy*& proxy, const bool requestDestroy = true) {
        if (!proxy)
            return;
        if (requestDestroy)
            marshal(proxy, 0, nullptr, 1, destroyFlag, nullptr);
        else
            destroyProxy(proxy);
        proxy = nullptr;
    }

    void release(Surface& surface) {
        for (auto& [swapchain, content] : surface.contents) {
            static_cast<void>(swapchain);
            release(content->proxy);
        }
        surface.contents.clear();
        release(surface.surface);
    }

    ~Impl() {
        // Driver surfaces/swapchains have already retired. Wake and join before
        // freeing callback data, queues, the display or dynamically loaded code.
        stopReader.store(true);
        wakeReader();
        if (eventReader.joinable())
            eventReader.join();
        if (readerWake >= 0) {
            close(readerWake);
            readerWake = -1;
        }
        for (auto& [handle, surface] : surfaces) {
            static_cast<void>(handle);
            release(*surface);
        }
        release(factory);
        release(compositor, false);
        release(registry, false);
        if (display) {
            displayFlush(display);
            if (queue)
                destroyQueue(queue);
            displayDisconnect(display);
        }
        if (xlibLibrary)
            dlclose(xlibLibrary);
        if (xcbLibrary)
            dlclose(xcbLibrary);
        if (waylandLibrary)
            dlclose(waylandLibrary);
    }

    bool resolve() {
        waylandLibrary = dlopen("libwayland-client.so.0", RTLD_NOW | RTLD_LOCAL);
        xcbLibrary = dlopen("libxcb.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!waylandLibrary || !xcbLibrary)
            return false;
#define WAYLAND(member, name) if (!symbol(waylandLibrary, member, name)) return false
        WAYLAND(displayConnect, "wl_display_connect");
        WAYLAND(displayDisconnect, "wl_display_disconnect");
        WAYLAND(displayGetFd, "wl_display_get_fd");
        WAYLAND(displayFlush, "wl_display_flush");
        WAYLAND(displayGetError, "wl_display_get_error");
        WAYLAND(createQueue, "wl_display_create_queue");
        WAYLAND(destroyQueue, "wl_event_queue_destroy");
        WAYLAND(dispatchPending, "wl_display_dispatch_queue_pending");
        WAYLAND(prepareRead, "wl_display_prepare_read_queue");
        WAYLAND(readEvents, "wl_display_read_events");
        WAYLAND(cancelRead, "wl_display_cancel_read");
        WAYLAND(marshalConstructor, "wl_proxy_marshal_array_constructor_versioned");
        WAYLAND(marshalRequest, "wl_proxy_marshal_array");
        WAYLAND(addListener, "wl_proxy_add_listener");
        WAYLAND(setQueue, "wl_proxy_set_queue");
        WAYLAND(destroyProxy, "wl_proxy_destroy");
#undef WAYLAND
#define XCB(member, name) if (!symbol(xcbLibrary, member, name)) return false
        XCB(getGeometry, "xcb_get_geometry");
        XCB(geometryReply, "xcb_get_geometry_reply");
        XCB(internAtom, "xcb_intern_atom");
        XCB(atomReply, "xcb_intern_atom_reply");
        XCB(getProperty, "xcb_get_property");
        XCB(propertyReply, "xcb_get_property_reply");
        XCB(propertyValue, "xcb_get_property_value");
#undef XCB
        registryInterface = static_cast<const wl_interface*>(
            dlsym(waylandLibrary, "wl_registry_interface"));
        compositorInterface = static_cast<const wl_interface*>(
            dlsym(waylandLibrary, "wl_compositor_interface"));
        surfaceInterface = static_cast<const wl_interface*>(
            dlsym(waylandLibrary, "wl_surface_interface"));
        callbackInterface = static_cast<const wl_interface*>(
            dlsym(waylandLibrary, "wl_callback_interface"));
        createTypes = {surfaceInterface, &contentInterface};
        return registryInterface && compositorInterface && surfaceInterface &&
            callbackInterface;
    }

    wl_proxy* bind(const uint32_t name, const wl_interface& interface,
            const uint32_t version = 1) {
        wl_argument args[4]{{.u = name}, {.s = interface.name}, {.u = version}, {.o = nullptr}};
        auto* proxy = marshal(registry, 0, &interface, version, 0, args);
        if (proxy)
            setQueue(proxy, queue);
        return proxy;
    }

    static void global(void* data, wl_proxy*, const uint32_t name,
            const char* interface, const uint32_t version) {
        auto& self = *static_cast<Impl*>(data);
        if (version == 0)
            return;
        if (!self.compositor && std::strcmp(interface, "wl_compositor") == 0)
            self.compositor = self.bind(name, *self.compositorInterface);
        else if (!self.factory && std::strcmp(interface, self.factoryInterface.name) == 0) {
            self.factoryVersion = std::min(version, uint32_t{2});
            self.factory = self.bind(name, self.factoryInterface, self.factoryVersion);
        }
    }

    static void globalRemoved(void*, wl_proxy*, uint32_t) {}
    static void syncDone(void* data, wl_proxy*, uint32_t) {
        *static_cast<bool*>(data) = true;
    }

    bool discover() {
        wl_argument newId{.o = nullptr};
        registry = marshal(reinterpret_cast<wl_proxy*>(display), 1,
            registryInterface, 1, 0, &newId);
        if (!registry)
            return false;
        setQueue(registry, queue);
        static void (*registryListener[])(void){
            reinterpret_cast<void (*)(void)>(global),
            reinterpret_cast<void (*)(void)>(globalRemoved),
        };
        if (addListener(registry, registryListener, this) != 0)
            return false;

        bool done{};
        auto* callback = marshal(reinterpret_cast<wl_proxy*>(display), 0,
            callbackInterface, 1, 0, &newId);
        if (!callback)
            return false;
        setQueue(callback, queue);
        static void (*callbackListener[])(void){
            reinterpret_cast<void (*)(void)>(syncDone),
        };
        bool success = addListener(callback, callbackListener, &done) == 0;
        const auto deadline = std::chrono::steady_clock::now() + discoveryTimeout;
        while (success && !done) {
            if (dispatchPending(display, queue) < 0) {
                success = false;
                break;
            }
            if (done)
                break;
            if (prepareRead(display, queue) != 0)
                continue;
            const int flush = displayFlush(display);
            const bool writeBlocked = flush < 0 && errno == EAGAIN;
            const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                deadline - std::chrono::steady_clock::now()).count();
            pollfd fd{displayGetFd(display), static_cast<short>(POLLIN | (writeBlocked ? POLLOUT : 0)), 0};
            if (remaining <= 0 || (flush < 0 && !writeBlocked) ||
                    poll(&fd, 1, static_cast<int>(remaining)) <= 0 ||
                    (fd.revents & (POLLERR | POLLHUP | POLLNVAL))) {
                cancelRead(display);
                success = false;
                break;
            }
            if (fd.revents & POLLIN)
                success = readEvents(display) >= 0;
            else
                cancelRead(display);
        }
        destroyProxy(callback);
        release(registry, false);
        return success && done && compositor && factory && displayFlush(display) >= 0;
    }

    std::optional<uint32_t> cardinal(xcb_connection_t* connection,
            const xcb_window_t root, const std::string_view name,
            bool* missing = nullptr) {
        if (missing)
            *missing = false;
        Reply<xcb_intern_atom_reply_t> atom(atomReply(connection,
            internAtom(connection, 1, static_cast<uint16_t>(name.size()), name.data()),
            nullptr), &std::free);
        if (!atom)
            return std::nullopt;
        if (atom->atom == XCB_ATOM_NONE) {
            if (missing)
                *missing = true;
            return std::nullopt;
        }
        Reply<xcb_get_property_reply_t> value(propertyReply(connection,
            getProperty(connection, 0, root, atom->atom, XCB_ATOM_CARDINAL, 0, 1),
            nullptr), &std::free);
        if (missing && value && value->type == XCB_ATOM_NONE &&
                value->format == 0 && value->value_len == 0 && value->bytes_after == 0)
            *missing = true;
        if (!value || value->type != XCB_ATOM_CARDINAL || value->format != 32 ||
                value->value_len != 1 || value->bytes_after != 0)
            return std::nullopt;
        uint32_t result{};
        std::memcpy(&result, propertyValue(value.get()), sizeof(result));
        return result;
    }

    static void pastTiming(void* data, wl_proxy*, uint32_t id,
            uint32_t desiredHi, uint32_t desiredLo, uint32_t actualHi, uint32_t actualLo,
            uint32_t earliestHi, uint32_t earliestLo, uint32_t marginHi, uint32_t marginLo) {
        auto& content = *static_cast<Content*>(data);
        if (content.timingVersion >= 2)
            return; // V2 reports are owned; legacy events can be broadcast.
        const auto time = [](const uint32_t hi, const uint32_t lo) {
            const uint64_t ns = (uint64_t{hi} << 32) | lo;
            return ns <= static_cast<uint64_t>(INT64_MAX)
                ? OrderedPresentTimeline::TimePoint{std::chrono::duration_cast<
                    OrderedPresentTimeline::Clock::duration>(std::chrono::nanoseconds(ns))}
                : OrderedPresentTimeline::TimePoint{};
        };
        const uint64_t earliest = (uint64_t{earliestHi} << 32) | earliestLo;
        const uint64_t margin = (uint64_t{marginHi} << 32) | marginLo;
        // Gamescope sends uint64_t(predicted refresh - first latch). VRR can
        // latch after that prediction, wrapping the wire margin. Recover the
        // latch with unsigned subtraction before validating clock range; a
        // wrapped negative margin is not missing GPU-readiness evidence.
        const uint64_t ready = earliest - margin;
        const bool validReadiness = earliest > 0 && earliest <= static_cast<uint64_t>(INT64_MAX) &&
            ready > 0 && ready <= static_cast<uint64_t>(INT64_MAX);
        // The reported present time lets the owner detect outputs that queued a
        // whole refresh behind its deadlines.
        const auto displayed = time(actualHi, actualLo);
        if (validReadiness) {
            // Preserve only positive latch-to-refresh room. Stale predictions
            // have no allowance and must not move the recovered latch earlier.
            const uint64_t prediction = std::max(earliest, ready);
            content.presentTimeline.feedback(id, time(desiredHi, desiredLo),
                time(static_cast<uint32_t>(prediction >> 32),
                    static_cast<uint32_t>(prediction)),
                std::chrono::duration_cast<OrderedPresentTimeline::Clock::duration>(
                    std::chrono::nanoseconds(prediction - ready)), displayed);
        } else
            content.presentTimeline.feedback(id, time(desiredHi, desiredLo), {}, {}, displayed);
        if (content.timing) {
            const auto frame = content.timing->feedback(id,
                (uint64_t{desiredHi} << 32) | desiredLo,
                (uint64_t{actualHi} << 32) | actualLo,
                validReadiness && ready > earliest, validReadiness ? ready : 0);
            if (frame && present_diagnostics::bridgeFramesEnabled())
                present_diagnostics::logBridgeFrame(content.diagnosticId, 1, *frame);
        }
    }
    static void refreshCycle(void* data, wl_proxy*, uint32_t hi, uint32_t lo) {
        auto& content = *static_cast<Content*>(data);
        // Gamescope sends this to the swapchains of one surface, including its
        // frame limiter. Version two owns the cycle through timing_properties.
        if (content.timingVersion == 1) {
            content.refreshCycleNs = (uint64_t{hi} << 32) | lo;
            if (content.surfaceState)
                content.surfaceState->legacyRefreshCycleNs = content.refreshCycleNs;
        }
    }
    static void presentTiming(void* data, wl_proxy*, uint32_t serialHi, uint32_t serialLo,
            uint32_t queueHi, uint32_t queueLo, uint32_t latchHi, uint32_t latchLo,
            uint32_t pixelHi, uint32_t pixelLo) {
        auto& content = *static_cast<Content*>(data);
        const uint64_t serial = (uint64_t{serialHi} << 32) | serialLo;
        const uint64_t queueEnd = (uint64_t{queueHi} << 32) | queueLo;
        const uint64_t latch = (uint64_t{latchHi} << 32) | latchLo;
        const uint64_t pixel = (uint64_t{pixelHi} << 32) | pixelLo;
        const auto now = OrderedPresentTimeline::Clock::now();
        const auto nowNs = static_cast<uint64_t>(std::chrono::duration_cast<
            std::chrono::nanoseconds>(now.time_since_epoch()).count());
        // A missing stage is not zero work; an invalid stage cannot train the
        // estimator. Pixel-out is a prediction and need not follow the latch.
        const bool valid = queueEnd > 0 && queueEnd <= static_cast<uint64_t>(INT64_MAX) &&
            (!latch || (queueEnd <= latch && latch <= nowNs));
        content.presentTimeline.feedbackTiming(serial, valid
            ? OrderedPresentTimeline::TimePoint{std::chrono::duration_cast<
                OrderedPresentTimeline::Clock::duration>(std::chrono::nanoseconds(queueEnd))}
            : OrderedPresentTimeline::TimePoint{}, now,
            pixel && pixel <= static_cast<uint64_t>(INT64_MAX)
                ? OrderedPresentTimeline::TimePoint{std::chrono::duration_cast<
                    OrderedPresentTimeline::Clock::duration>(std::chrono::nanoseconds(pixel))}
                : OrderedPresentTimeline::TimePoint{});
        if (content.timing) {
            const auto frame = content.timing->feedbackTiming(
                serial, queueEnd, latch, pixel, nowNs);
            if (frame && present_diagnostics::bridgeFramesEnabled())
                present_diagnostics::logBridgeFrame(content.diagnosticId, 2, *frame);
        }
    }
    static void timingProperties(void* data, wl_proxy*, uint32_t durationHi,
            uint32_t durationLo, uint32_t intervalHi, uint32_t intervalLo) {
        auto& content = *static_cast<Content*>(data);
        content.refreshCycleNs = (uint64_t{durationHi} << 32) | durationLo;
        content.refreshIntervalNs = (uint64_t{intervalHi} << 32) | intervalLo;
    }
    static void retired(void* data, wl_proxy*) {
        static_cast<Content*>(data)->retired = true;
    }
    static void ignoreOutput(void*, wl_proxy*, void*) {}

    std::optional<VkResult> create(VkInstance instance,
            PFN_vkGetInstanceProcAddr next, xcb_connection_t* connection,
            Display* xlibDisplay, const uint32_t window,
            const VkAllocationCallbacks* allocator,
            VkSurfaceKHR* output) {
        if (!ready || !connection || !window || !output)
            return std::nullopt;
        Reply<xcb_get_geometry_reply_t> geometry(geometryReply(connection,
            getGeometry(connection, window), nullptr), &std::free);
        if (!geometry)
            return std::nullopt;
        const auto server = cardinal(connection, geometry->root,
            "GAMESCOPE_XWAYLAND_SERVER_ID");
        const auto pid = cardinal(connection, geometry->root, "GAMESCOPE_PID");
        if (!server || !pid || *pid == 0 ||
                (peerPid > 0 && *pid != static_cast<uint32_t>(peerPid)))
            return std::nullopt;
        // Leave Wine's hidden copy source on the application's X11 WSI.
        // Binding a private Wayland surface here bypasses that copy entirely.
        if (offscreenX11Window({connection, window}))
            return std::nullopt;
        auto createWayland = reinterpret_cast<PFN_vkCreateWaylandSurfaceKHR>(
            next(instance, "vkCreateWaylandSurfaceKHR"));
        if (!createWayland)
            return std::nullopt;

        auto state = std::make_unique<Surface>();
        state->owner = this;
        state->instance = instance;
        state->next = next;
        state->xlibDisplay = xlibDisplay;
        state->server = *server;
        state->window = window;
        // A game server created after Gamescope's output mode was established
        // can lack this property until the next output change. Reuse the
        // validated server-zero resolver only for missing capability; an
        // explicit local SDR value must remain authoritative.
        if (allowHdr) {
            bool missing{};
            const auto localHdr = cardinal(connection, geometry->root,
                "GAMESCOPE_HDR_OUTPUT_FEEDBACK", &missing);
            state->hdrOutput = localHdr ? *localHdr == 1 :
                (missing && *server != 0 && rootHdrOutput && rootHdrOutput(*pid).value_or(false));
        }
        state->connection = connection;
        wl_argument newId{.o = nullptr};
        state->surface = marshal(compositor, 0, surfaceInterface, 1, 0, &newId);
        if (!state->surface)
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        setQueue(state->surface, queue);
        static void (*surfaceListener[])(void){
            reinterpret_cast<void (*)(void)>(ignoreOutput),
            reinterpret_cast<void (*)(void)>(ignoreOutput),
        };
        if (addListener(state->surface, surfaceListener, nullptr) != 0) {
            release(*state);
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        const VkWaylandSurfaceCreateInfoKHR info{
            .sType = VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR,
            .display = display,
            .surface = reinterpret_cast<wl_surface*>(state->surface),
        };
        const VkResult result = createWayland(instance, &info, allocator, output);
        if (result != VK_SUCCESS) {
            std::cerr << "MAKO Renderer: spatial scaling surface bridge: "
                      << "operation=create-wayland-surface; result=" << result << '\n';
            release(*state);
            return result;
        }
        try {
            surfaces.emplace(*output, std::move(state));
        } catch (...) {
            const auto destroy = reinterpret_cast<PFN_vkDestroySurfaceKHR>(
                next(instance, "vkDestroySurfaceKHR"));
            destroy(instance, *output, allocator);
            if (state)
                release(*state);
            *output = VK_NULL_HANDLE;
            throw;
        }
        flush();
        std::cerr << "MAKO Renderer: spatial scaling surface bridge: "
                  << "surface=" << *output << "; xwayland_server=" << *server
                  << "; window=" << window
                  << "; transport=wayland; gamescope_wsi=isolated"
                     "; application_surface=x11; extent_contract=window\n";
        return VK_SUCCESS;
    }
};

bool mako::layer::needsGamescopeScalingSurface(
        const bool scalingProvisioned, const bool wsiIsolated,
        const bool spatialRole, const bool splitChain,
        const std::string_view gamescopeDisplay, const std::string_view waylandDisplay,
        const std::string_view runtimeDirectory, const bool inheritedSocket) {
    if (!scalingProvisioned || !wsiIsolated || spatialRole || splitChain ||
            gamescopeDisplay.empty())
        return false;
    if (waylandDisplay.empty() || waylandDisplay == gamescopeDisplay)
        return true;
    if (inheritedSocket)
        return false;

    const auto socketPath = [runtimeDirectory](const std::string_view display) {
        if (display.front() == '/')
            return std::string(display);
        if (runtimeDirectory.empty())
            return std::string{};
        return std::string(runtimeDirectory) + '/' + std::string(display);
    };
    const auto gamescopePath = socketPath(gamescopeDisplay);
    const auto waylandPath = socketPath(waylandDisplay);
    if (gamescopePath.empty() || waylandPath.empty())
        return false;
    struct stat gamescopeInfo{};
    if (stat(gamescopePath.c_str(), &gamescopeInfo) != 0 ||
            !S_ISSOCK(gamescopeInfo.st_mode))
        return false;
    struct stat waylandInfo{};
    if (stat(waylandPath.c_str(), &waylandInfo) != 0) {
        // Pressure Vessel can supply a missing default WAYLAND_DISPLAY even
        // when Gamescope's separate socket is available. The subsequent peer
        // and X11 server checks still have to prove this compositor owns us.
        return errno == ENOENT || errno == ENOTDIR;
    }
    return S_ISSOCK(waylandInfo.st_mode) &&
        gamescopeInfo.st_dev == waylandInfo.st_dev &&
        gamescopeInfo.st_ino == waylandInfo.st_ino;
}

GamescopeScalingSurface::GamescopeScalingSurface(const bool allowHdr,
        HdrOutputQuery rootHdrOutput) : impl(std::make_unique<Impl>()) {
    impl->allowHdr = allowHdr;
    impl->rootHdrOutput = std::move(rootHdrOutput);
}
GamescopeScalingSurface::~GamescopeScalingSurface() = default;

bool GamescopeScalingSurface::connect() {
    if (!impl->resolve())
        return false;
    impl->display = impl->displayConnect(std::getenv("GAMESCOPE_WAYLAND_DISPLAY"));
    if (!impl->display)
        return false;
    ucred peer{};
    socklen_t peerSize = sizeof(peer);
    if (getsockopt(impl->displayGetFd(impl->display), SOL_SOCKET, SO_PEERCRED,
            &peer, &peerSize) != 0 || peerSize != sizeof(peer) || peer.pid < 0)
        return false;
    // A compositor outside Flatpak's PID namespace legitimately has PID zero.
    // Keep the existing Gamescope protocol/root-property admission in that
    // case; a failed credential lookup is not evidence of namespace isolation.
    impl->peerPid = peer.pid;
    impl->queue = impl->createQueue(impl->display);
    impl->ready = impl->queue && impl->discover() && impl->startReader();
    return impl->ready;
}

std::optional<VkResult> GamescopeScalingSurface::create(VkInstance instance,
        PFN_vkGetInstanceProcAddr next, const VkXcbSurfaceCreateInfoKHR& info,
        const VkAllocationCallbacks* allocator, VkSurfaceKHR* surface) {
    const std::lock_guard lock(impl->mutex);
    if (info.pNext || info.flags)
        return std::nullopt;
    return impl->create(instance, next, info.connection, nullptr, info.window,
        allocator, surface);
}

std::optional<VkResult> GamescopeScalingSurface::create(VkInstance instance,
        PFN_vkGetInstanceProcAddr next, const VkXlibSurfaceCreateInfoKHR& info,
        const VkAllocationCallbacks* allocator, VkSurfaceKHR* surface) {
    const std::lock_guard lock(impl->mutex);
    if (info.pNext || info.flags || !impl->ready)
        return std::nullopt;
    if (!impl->xlibLibrary) {
        impl->xlibLibrary = dlopen("libX11-xcb.so.1", RTLD_NOW | RTLD_LOCAL);
        if (impl->xlibLibrary)
            symbol(impl->xlibLibrary, impl->getXcbConnection, "XGetXCBConnection");
    }
    if (!impl->getXcbConnection)
        return std::nullopt;
    return impl->create(instance, next, impl->getXcbConnection(info.dpy), info.dpy,
        static_cast<uint32_t>(info.window), allocator, surface);
}

void GamescopeScalingSurface::destroy(const VkSurfaceKHR surface) {
    const std::lock_guard lock(impl->mutex);
    const auto found = impl->surfaces.find(surface);
    if (found == impl->surfaces.end())
        return;
    impl->release(*found->second);
    impl->surfaces.erase(found);
    impl->flush();
}

bool GamescopeScalingSurface::owns(const VkSurfaceKHR surface) const {
    const std::lock_guard lock(impl->mutex);
    return impl->surfaces.contains(surface);
}

bool GamescopeScalingSurface::hdrEnabled() const {
    return impl->allowHdr;
}

bool GamescopeScalingSurface::createSwapchain(
        const VkSurfaceKHR surface, const VkSwapchainKHR swapchain,
        const VkSwapchainCreateInfoKHR& info, const VkExtent2D applicationExtent,
        const uint32_t imageCount,
        const std::string_view engineName,
        const std::optional<VkPresentModeKHR> compositorPresentMode,
        const uint32_t refreshHz) {
    const std::lock_guard lock(impl->mutex);
    const auto found = impl->surfaces.find(surface);
    if (found == impl->surfaces.end())
        return true;
    auto& state = *found->second;
    if (state.contents.contains(swapchain))
        return true;

    // Gamescope can retain the X11 window size while an application explicitly
    // chooses another rendering extent. Invalidate only a source that matched
    // an observed window extent, rather than treating every override as stale.
    const auto extent = impl->windowExtent(state);
    if (!extent)
        return false;
    auto content = std::make_unique<Impl::Content>();
    content->owner = impl.get();
    content->hdr = state.hdrOutput &&
        (info.imageColorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT ||
         info.imageColorSpace == VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT);
    // Explicit swapchain-maintenance scaling can legally use an image size
    // different from the window. Leave that lower-WSI contract in charge.
    bool exactWindowExtent = true;
    for (auto* node = static_cast<const VkBaseInStructure*>(info.pNext);
            node; node = node->pNext) {
#if defined(VK_KHR_swapchain_maintenance1)
        if (node->sType == VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_SCALING_CREATE_INFO_KHR)
            exactWindowExtent = reinterpret_cast<const VkSwapchainPresentScalingCreateInfoKHR*>(node)
                ->scalingBehavior == 0;
#elif defined(VK_EXT_swapchain_maintenance1)
        if (node->sType == VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_SCALING_CREATE_INFO_EXT)
            exactWindowExtent = reinterpret_cast<const VkSwapchainPresentScalingCreateInfoEXT*>(node)
                ->scalingBehavior == 0;
#endif
    }
    const bool explicitPresentationScaling = !exactWindowExtent;
    if (exactWindowExtent && !sameExtent(applicationExtent, *extent) &&
            (!state.queriedExtent || !sameExtent(applicationExtent, *state.queriedExtent)))
        exactWindowExtent = false;
    if (exactWindowExtent)
        content->applicationExtent = applicationExtent;
    content->compositorPresentMode = compositorPresentMode;
    content->refreshHz = refreshHz;
    content->timingVersion = impl->factoryVersion;
    content->presentTimeline.enableNativeLatchPlacement();
    content->surfaceState = &state;
    // A recreated swapchain (resolution, HDR or out-of-date) receives no new
    // legacy cycle until the limit changes, so it starts from the surface's.
    if (content->timingVersion == 1)
        content->refreshCycleNs = state.legacyRefreshCycleNs;
    if (present_diagnostics::enabled()) {
        content->timing = std::make_unique<present_diagnostics::BridgePresentTiming>(
            content->timingVersion >= 2);
        content->diagnosticId = present_diagnostics::allocateContextId();
    }
    wl_argument createArgs[2]{{.o = state.surface}, {.o = nullptr}};
    content->proxy = impl->marshal(
        impl->factory, impl->factoryVersion >= 2 ? 2 : 1,
        &impl->contentInterface, impl->factoryVersion, 0, createArgs
    );
    static void (*contentListener[])(void){
        reinterpret_cast<void (*)(void)>(Impl::pastTiming),
        reinterpret_cast<void (*)(void)>(Impl::refreshCycle),
        reinterpret_cast<void (*)(void)>(Impl::retired),
        reinterpret_cast<void (*)(void)>(Impl::presentTiming),
        reinterpret_cast<void (*)(void)>(Impl::timingProperties),
    };
    if (!content->proxy || impl->addListener(
            content->proxy, contentListener, content.get()) != 0) {
        impl->release(content->proxy);
        return false;
    }
    impl->setQueue(content->proxy, impl->queue);
    const std::string engine(engineName);
    wl_argument feedback[7]{
        {.u = imageCount},
        {.u = static_cast<uint32_t>(info.imageFormat)},
        {.u = static_cast<uint32_t>(info.imageColorSpace)},
        {.u = static_cast<uint32_t>(info.compositeAlpha)},
        {.u = static_cast<uint32_t>(info.preTransform)},
        {.u = static_cast<uint32_t>(info.clipped)},
        {.s = engine.c_str()},
    };
    impl->marshal(content->proxy, 2, nullptr, 1, 0, feedback);
    state.contents.emplace(swapchain, std::move(content));
    if (impl->flush() < 0 && errno != EAGAIN) {
        const auto inserted = state.contents.find(swapchain);
        impl->release(inserted->second->proxy);
        state.contents.erase(inserted);
        return false;
    }
    // Creation keeps its specified return codes; acquisition requests
    // recreation before touching the application's semaphore or fence.
    impl->observeWindowExtent(state, surface, *extent, "swapchain-create");
    if (present_diagnostics::enabled()) {
        std::cerr << "MAKO Renderer: spatial scaling window extent: "
                  << "operation=swapchain-create; pid=" << getpid()
                  << "; surface=" << surface
                  << "; swapchain=" << swapchain
                  << "; window=" << state.window
                  << "; queried=" << state.queriedExtent.value_or(VkExtent2D{}).width
                  << 'x' << state.queriedExtent.value_or(VkExtent2D{}).height
                  << "; query_generation=" << state.extentQueryGeneration
                  << "; application=" << applicationExtent.width << 'x' << applicationExtent.height
                  << "; current=" << extent->width << 'x' << extent->height
                  << "; presentation=" << info.imageExtent.width << 'x' << info.imageExtent.height
                  << "; exact_window_extent=" << exactWindowExtent
                  << "; extent_contract=" << (explicitPresentationScaling ? "presentation-scaling"
                      : exactWindowExtent ? "window" : "application-override") << '\n';
    }
    return true;
}

void GamescopeScalingSurface::destroySwapchain(
        const VkSurfaceKHR surface, const VkSwapchainKHR swapchain) {
    const std::lock_guard lock(impl->mutex);
    const auto found = impl->surfaces.find(surface);
    if (found == impl->surfaces.end())
        return;
    const auto content = found->second->contents.find(swapchain);
    if (content == found->second->contents.end())
        return;
    impl->release(content->second->proxy);
    found->second->contents.erase(content);
    impl->flush();
}

VkResult GamescopeScalingSurface::acquisitionResult(
        const VkSurfaceKHR surface, const VkSwapchainKHR swapchain) const {
    const std::lock_guard lock(impl->mutex);
    const auto found = impl->surfaces.find(surface);
    if (found == impl->surfaces.end())
        return VK_SUCCESS;
    const auto content = found->second->contents.find(swapchain);
    if (content == found->second->contents.end())
        return VK_SUCCESS;
    const auto result = impl->dispatch(*found->second, content->second.get(),
        surface, swapchain, "acquire");
    return result == VK_SUCCESS ? content->second->acquisitionResult : result;
}

std::optional<VkResult> GamescopeScalingSurface::applicationCapabilities(
        const VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR& capabilities) const {
    const std::lock_guard lock(impl->mutex);
    const auto found = impl->surfaces.find(surface);
    if (found == impl->surfaces.end())
        return std::nullopt;
    auto& state = *found->second;
    const auto extent = impl->windowExtent(state);
    if (!extent)
        return VK_ERROR_SURFACE_LOST_KHR;
    if (extent->width < capabilities.minImageExtent.width ||
            extent->height < capabilities.minImageExtent.height ||
            extent->width > capabilities.maxImageExtent.width ||
            extent->height > capabilities.maxImageExtent.height)
        return VK_ERROR_SURFACE_LOST_KHR;
    ++state.extentQueryGeneration;
    if (present_diagnostics::enabled() &&
            (!state.queriedExtent || !sameExtent(*state.queriedExtent, *extent))) {
        std::cerr << "MAKO Renderer: spatial scaling window extent: "
                  << "operation=capability-query; pid=" << getpid()
                  << "; surface=" << surface
                  << "; window=" << state.window
                  << "; previous=" << state.queriedExtent.value_or(VkExtent2D{}).width
                  << 'x' << state.queriedExtent.value_or(VkExtent2D{}).height
                  << "; current=" << extent->width << 'x' << extent->height
                  << "; query_generation=" << state.extentQueryGeneration << '\n';
    }
    state.queriedExtent = *extent;
    impl->observeWindowExtent(state, surface, *extent, "capability-query");
    // Both Xlib and XCB expose a concrete window extent. Leaking Wayland's
    // UINT32_MAX sentinel can break startup before an application has even
    // created a swapchain. Query the live geometry rather than the creation
    // size so recreation follows resizes, without doing X11 work at present.
    capabilities.currentExtent = *extent;
    capabilities.minImageExtent = *extent;
    capabilities.maxImageExtent = *extent;
    return VK_SUCCESS;
}

std::optional<std::vector<VkSurfaceFormatKHR>>
GamescopeScalingSurface::applicationFormats(
        const VkPhysicalDevice physicalDevice, const VkSurfaceKHR surface,
        const PFN_vkGetPhysicalDeviceSurfaceFormatsKHR lowerFormats) const {
    return applicationFormats(surface, [&](const VkSurfaceKHR queriedSurface) {
        return enumerateFormats(physicalDevice, queriedSurface, lowerFormats);
    });
}

std::optional<std::vector<VkSurfaceFormatKHR>>
GamescopeScalingSurface::applicationFormats(
        const VkSurfaceKHR surface, const FormatQuery& query) const {
    const std::lock_guard lock(impl->mutex);
    const auto found = impl->surfaces.find(surface);
    if (found == impl->surfaces.end())
        return std::nullopt;
    auto& state = *found->second;
    const auto waylandFormats = query(surface);
    if (!waylandFormats)
        return std::nullopt;

    const auto destroy = reinterpret_cast<PFN_vkDestroySurfaceKHR>(
        state.next(state.instance, "vkDestroySurfaceKHR"));
    if (!destroy)
        return std::nullopt;
    VkSurfaceKHR nativeSurface{VK_NULL_HANDLE};
    VkResult result = VK_ERROR_EXTENSION_NOT_PRESENT;
    if (state.xlibDisplay) {
        const auto create = reinterpret_cast<PFN_vkCreateXlibSurfaceKHR>(
            state.next(state.instance, "vkCreateXlibSurfaceKHR"));
        if (create) {
            const VkXlibSurfaceCreateInfoKHR info{
                .sType = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR,
                .dpy = state.xlibDisplay,
                .window = state.window,
            };
            result = create(state.instance, &info, nullptr, &nativeSurface);
        }
    } else {
        const auto create = reinterpret_cast<PFN_vkCreateXcbSurfaceKHR>(
            state.next(state.instance, "vkCreateXcbSurfaceKHR"));
        if (create) {
            const VkXcbSurfaceCreateInfoKHR info{
                .sType = VK_STRUCTURE_TYPE_XCB_SURFACE_CREATE_INFO_KHR,
                .connection = state.connection,
                .window = state.window,
            };
            result = create(state.instance, &info, nullptr, &nativeSurface);
        }
    }
    if (result != VK_SUCCESS || nativeSurface == VK_NULL_HANDLE)
        return std::nullopt;
    struct NativeSurfaceGuard {
        VkInstance instance;
        VkSurfaceKHR surface;
        PFN_vkDestroySurfaceKHR destroy;
        ~NativeSurfaceGuard() { destroy(instance, surface, nullptr); }
    } nativeGuard{state.instance, nativeSurface, destroy};
    const auto nativeFormats = query(nativeSurface);
    if (!nativeFormats)
        return std::nullopt;

    const auto anyFormat = [](const std::vector<VkSurfaceFormatKHR>& formats) {
        return formats.size() == 1 &&
            formats.front().format == VK_FORMAT_UNDEFINED;
    };
    std::vector<VkSurfaceFormatKHR> exposed;
    if (anyFormat(*nativeFormats)) {
        exposed = *waylandFormats;
    } else if (anyFormat(*waylandFormats)) {
        exposed = *nativeFormats;
    } else {
        for (const auto& native : *nativeFormats) {
            if (std::ranges::any_of(*waylandFormats,
                    [&](const VkSurfaceFormatKHR& wayland) {
                        return native.format == wayland.format &&
                            native.colorSpace == wayland.colorSpace;
                    }) && std::ranges::none_of(exposed,
                    [&](const VkSurfaceFormatKHR& selected) {
                        return native.format == selected.format &&
                            native.colorSpace == selected.colorSpace;
                    })) {
                exposed.push_back(native);
            }
        }
    }
    const bool waylandFallback = exposed.empty();
    if (waylandFallback)
        exposed = *waylandFormats;
    // The bridge owns colour interpretation. Only advertise its supported
    // opt-in HDR pairs, even if a newer lower WSI reports other colour spaces.
    std::erase_if(exposed, [](const auto& format) {
        return format.colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    });
    if (state.hdrOutput) {
        for (const auto& hdr : hdrFormats) {
            if (supportsHdrStorage(*waylandFormats, hdr.format) &&
                    std::ranges::none_of(exposed, [&](const auto& item) {
                        return item.format == hdr.format && item.colorSpace == hdr.colorSpace;
                    }))
                exposed.push_back(hdr);
        }
    }
    if (!state.formatPolicyLogged) {
        state.formatPolicyLogged = true;
        std::cerr << "MAKO Renderer: spatial scaling surface formats: "
                  << "native=" << nativeFormats->size()
                  << "; wayland=" << waylandFormats->size()
                  << "; shared=" << exposed.size()
                  << "; action=" << (waylandFallback ? "wayland-fallback" : "intersection")
                  << '\n';
    }
    return exposed;
}

std::optional<VkResult> GamescopeScalingSurface::applicationFormats2(
        const VkPhysicalDevice physicalDevice,
        const VkPhysicalDeviceSurfaceInfo2KHR& info, uint32_t* count,
        VkSurfaceFormat2KHR* output,
        const PFN_vkGetPhysicalDeviceSurfaceFormats2KHR lowerFormats) const {
    if (!count || !lowerFormats)
        return std::nullopt;
    bool compressionRequested{};
    if (output) {
        for (uint32_t i = 0; i < *count; ++i) {
            const auto* node = static_cast<const VkBaseOutStructure*>(output[i].pNext);
            if (!node)
                continue;
            // This is the only defined SurfaceFormat2 output extension.
            // Unknown future chains retain driver dispatch without mutation.
            if (node->sType != VK_STRUCTURE_TYPE_IMAGE_COMPRESSION_PROPERTIES_EXT || node->pNext)
                return std::nullopt;
            compressionRequested = true;
        }
    }
    std::vector<VkSurfaceFormatKHR> waylandFormats;
    std::vector<VkImageCompressionPropertiesEXT> waylandCompression;
    const auto exposed = applicationFormats(info.surface,
        [&](const VkSurfaceKHR surface) -> std::optional<std::vector<VkSurfaceFormatKHR>> {
            auto queriedInfo = info;
            queriedInfo.surface = surface;
            for (uint32_t attempt = 0; attempt < 3; ++attempt) {
                uint32_t available{};
                if (lowerFormats(physicalDevice, &queriedInfo, &available, nullptr) != VK_SUCCESS ||
                        available == 0 || available > 256)
                    return std::nullopt;
                std::vector<VkSurfaceFormat2KHR> formats(available,
                    {.sType = VK_STRUCTURE_TYPE_SURFACE_FORMAT_2_KHR});
                std::vector<VkImageCompressionPropertiesEXT> compression;
                if (compressionRequested && surface == info.surface) {
                    compression.resize(available,
                        {.sType = VK_STRUCTURE_TYPE_IMAGE_COMPRESSION_PROPERTIES_EXT});
                    for (uint32_t i = 0; i < available; ++i)
                        formats[i].pNext = &compression[i];
                }
                const auto result = lowerFormats(physicalDevice, &queriedInfo,
                    &available, formats.data());
                if (result == VK_SUCCESS && available <= formats.size()) {
                    std::vector<VkSurfaceFormatKHR> pairs;
                    pairs.reserve(available);
                    for (uint32_t i = 0; i < available; ++i)
                        pairs.push_back(formats[i].surfaceFormat);
                    if (compressionRequested && surface == info.surface) {
                        waylandFormats = pairs;
                        waylandCompression = std::move(compression);
                    }
                    return pairs;
                }
                if (result != VK_INCOMPLETE)
                    return std::nullopt;
            }
            return std::nullopt;
        });
    if (!exposed)
        return std::nullopt;
    if (!output) {
        *count = static_cast<uint32_t>(exposed->size());
        return VK_SUCCESS;
    }
    const uint32_t written = std::min(*count, static_cast<uint32_t>(exposed->size()));
    // Resolve properties before touching caller output. HDR pairs use the
    // identical lower storage format with the bridge's normalized sRGB tag.
    std::vector<size_t> compressionIndices;
    if (compressionRequested) {
        compressionIndices.reserve(written);
        for (uint32_t i = 0; i < written; ++i) {
            const auto& pair = (*exposed)[i];
            const auto found = std::ranges::find_if(waylandFormats, [&](const auto& lower) {
                return (lower.format == pair.format || lower.format == VK_FORMAT_UNDEFINED) &&
                    lower.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
            });
            if (found == waylandFormats.end())
                return std::nullopt;
            compressionIndices.push_back(static_cast<size_t>(found - waylandFormats.begin()));
        }
    }
    for (uint32_t i = 0; i < written; ++i) {
        output[i].surfaceFormat = (*exposed)[i];
        if (output[i].pNext) {
            auto& properties = *static_cast<VkImageCompressionPropertiesEXT*>(output[i].pNext);
            const auto& lower = waylandCompression[compressionIndices[i]];
            properties.imageCompressionFlags = lower.imageCompressionFlags;
            properties.imageCompressionFixedRateFlags = lower.imageCompressionFixedRateFlags;
        }
    }
    *count = written;
    return written < exposed->size() ? VK_INCOMPLETE : VK_SUCCESS;
}

VkResult GamescopeScalingSurface::prepareSwapchain(
        const VkPhysicalDevice physicalDevice, VkSwapchainCreateInfoKHR& info,
        const PFN_vkGetPhysicalDeviceSurfaceFormatsKHR lowerFormats) const {
    const std::lock_guard lock(impl->mutex);
    const auto found = impl->surfaces.find(info.surface);
    if (found == impl->surfaces.end())
        return VK_SUCCESS;
    // A Wayland VkSurfaceKHR cannot become an X11 surface in place. Request
    // a fresh surface before creating any driver swapchain for a detached window.
    if (offscreenX11Window({found->second->connection, found->second->window}))
        return VK_ERROR_SURFACE_LOST_KHR;
    if (info.imageColorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
        return VK_SUCCESS;
    const bool hdr = std::ranges::any_of(hdrFormats, [&](const auto& format) {
        return format.format == info.imageFormat && format.colorSpace == info.imageColorSpace;
    });
    // Colour interpretation belongs to Gamescope's swapchain feedback. The
    // lower Wayland driver transports identical pixels in its supported format.
    if (!hdr && (info.imageColorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT ||
            info.imageColorSpace == VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT))
        return VK_ERROR_FORMAT_NOT_SUPPORTED;
    if (hdr) {
        if (!found->second->hdrOutput)
            return VK_ERROR_FORMAT_NOT_SUPPORTED;
        const auto formats = enumerateFormats(physicalDevice, info.surface, lowerFormats);
        if (!formats || !supportsHdrStorage(*formats, info.imageFormat))
            return VK_ERROR_FORMAT_NOT_SUPPORTED;
        info.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    }
    return VK_SUCCESS;
}

bool GamescopeScalingSurface::setHdrMetadata(const VkSurfaceKHR surface,
        const VkSwapchainKHR swapchain, const VkHdrMetadataEXT& metadata) {
    const std::lock_guard lock(impl->mutex);
    const auto found = impl->surfaces.find(surface);
    if (found == impl->surfaces.end())
        return false;
    const auto content = found->second->contents.find(swapchain);
    if (content == found->second->contents.end())
        return false;
    if (!content->second->hdr || content->second->retired)
        return true;
    // CTA-861 units from the pinned Gamescope protocol. Clamp malformed input
    // before integer conversion; no allocation, polling or roundtrip is needed.
    const auto quantize = [](const float value, const double scale) -> uint32_t {
        if (!std::isfinite(value) || value <= 0.0F)
            return 0;
        return static_cast<uint32_t>(std::round(std::min(65535.0, value * scale)));
    };
    const std::array values{
        quantize(metadata.displayPrimaryRed.x, 50000.0),
        quantize(metadata.displayPrimaryRed.y, 50000.0),
        quantize(metadata.displayPrimaryGreen.x, 50000.0),
        quantize(metadata.displayPrimaryGreen.y, 50000.0),
        quantize(metadata.displayPrimaryBlue.x, 50000.0),
        quantize(metadata.displayPrimaryBlue.y, 50000.0),
        quantize(metadata.whitePoint.x, 50000.0),
        quantize(metadata.whitePoint.y, 50000.0),
        quantize(metadata.maxLuminance, 1.0),
        quantize(metadata.minLuminance, 10000.0),
        quantize(metadata.maxContentLightLevel, 1.0),
        quantize(metadata.maxFrameAverageLightLevel, 1.0),
    };
    // Some games submit static metadata each frame. Compare the wire values
    // so insignificant float jitter adds neither requests nor socket flushes.
    if (content->second->hdrMetadata == values)
        return true;
    std::array<wl_argument, 12> args{};
    for (size_t index = 0; index < values.size(); ++index)
        args[index].u = values[index];
    impl->marshal(content->second->proxy, 4, nullptr, 1, 0, args.data());
    content->second->hdrMetadata = values;
    impl->flush();
    return true;
}

VkResult GamescopeScalingSurface::preparePresent(
        const VkSurfaceKHR surface, const VkSwapchainKHR swapchain,
        const double outputFps, const uint32_t refreshHz,
        const size_t outputBatchSize, const bool generationEnabled,
        const std::optional<uint64_t> sourceFrameSerial,
        std::optional<std::chrono::steady_clock::time_point>* const scheduledDeadline,
        const std::optional<std::chrono::steady_clock::time_point> sourceDeadline,
        std::optional<bool>* const generatedLeadReady,
        const bool followLimiterCycle,
        std::optional<uint32_t>* const limiterFps) {
    if (limiterFps)
        limiterFps->reset();
    std::unique_lock lock(impl->mutex);
    auto found = impl->surfaces.find(surface);
    if (found == impl->surfaces.end())
        return VK_SUCCESS;
    // The connection reader keeps feedback flowing even when Mesa uses explicit
    // synchronization or the game pauses. Only drain already-read events here;
    // socket waits and reads never run while holding the presentation lock.
    auto content = found->second->contents.find(swapchain);
    if (content == found->second->contents.end())
        return impl->failure(*found->second, nullptr, surface, swapchain,
            VK_ERROR_SURFACE_LOST_KHR, "missing-swapchain", "present");
    const auto dispatched = impl->dispatch(*found->second, content->second.get(),
        surface, swapchain, "present");
    if (dispatched != VK_SUCCESS)
        return dispatched;
    std::optional<OrderedPresentTimeline::Slot> slot;
    if (content->second->compositorPresentMode == VK_PRESENT_MODE_FIFO_KHR &&
            OrderedPresentTimeline::validRate(content->second->refreshHz)) {
        if (OrderedPresentTimeline::validRate(refreshHz))
            content->second->refreshHz = refreshHz;
        const auto now = OrderedPresentTimeline::Clock::now();
        if (sourceFrameSerial)
            content->second->presentTimeline.observeSourceBatch(now, *sourceFrameSerial);
        double outputRate = OrderedPresentTimeline::validRate(outputFps)
            ? outputFps : content->second->refreshHz;
        double refreshRate = content->second->refreshHz;
        // Unknown/variable sentinels cannot be converted into a clock.
        const auto validCycle = [](const uint64_t ns) {
            return ns >= 1000000 && ns <= 1000000000;
        };
        const auto cycle = content->second->refreshCycleNs;
        const bool versionTwo = content->second->timingVersion >= 2;
        const auto interval = content->second->refreshIntervalNs;
        const bool cycleKnown = validCycle(cycle) &&
            (!versionTwo || !validCycle(interval) || cycle >= interval);
        if (limiterFps && cycleKnown) {
            const auto fps = static_cast<uint32_t>(std::lround(1e9 / static_cast<double>(cycle)));
            if (fps < content->second->refreshHz)
                *limiterFps = fps;
        }
        if (versionTwo) {
            // Properties are swapchain-local and include compositor limiting.
            if (validCycle(interval))
                refreshRate = 1e9 / static_cast<double>(interval);
            // Adaptive generated output keeps refresh spacing, as on
            // version one: under a Steam limit equal to MAKO's cap its
            // recovery re-tries generation the limit cannot use, and paced
            // by the limiter cycle each try stalled the source 170-200 ms
            // about every 0.6 s on Gamescope 3.17 (26.9 instead of 30 FPS).
            if (cycleKnown && (followLimiterCycle || !generationEnabled))
                outputRate = std::min(outputRate, 1e9 / static_cast<double>(cycle));
            else if (generationEnabled && !followLimiterCycle && cycleKnown &&
                    (!validCycle(interval) || cycle > interval + 1000) &&
                    present_diagnostics::enabled() &&
                    !content->second->limiterIgnoredLogged) {
                content->second->limiterIgnoredLogged = true;
                std::cerr << "MAKO Renderer: present diagnostics: "
                             "operation=gamescope-limiter-ignored"
                          << " bridge=" << content->second->diagnosticId
                          << " timing_protocol=" << content->second->timingVersion
                          << " limiter_hz=" << (1e9 / static_cast<double>(cycle))
                          << " refresh_hz=" << refreshRate
                          << " reason=adaptive-keeps-refresh-spacing"
                          << " action=use-base-fps-cap-or-fixed\n";
            }
        } else if (followLimiterCycle && generationEnabled && cycleKnown) {
            // The legacy cycle also includes Gamescope's frame limiter, such as
            // 16.7 ms for a 60 FPS limit at 120 Hz. Spacing a Fixed plan's
            // outputs by the panel refresh put both outputs of a 2x pair in
            // one limited frame, and Gamescope discarded the first whenever
            // its queue was empty. Adaptive keeps refresh spacing: its
            // recovery re-tries generation that a limit equal to its cap
            // cannot use, and each try then cost whole limited frames, about
            // 200 ms of source stall every 1.3 s. A shorter cycle cannot
            // raise the refresh ceiling.
            outputRate = std::min(outputRate, 1e9 / static_cast<double>(cycle));
        } else if (generationEnabled && !followLimiterCycle && cycleKnown &&
                present_diagnostics::enabled() &&
                !content->second->limiterIgnoredLogged) {
            const double limiterHz = 1e9 / static_cast<double>(cycle);
            if (limiterHz + 0.5 < refreshRate) {
                content->second->limiterIgnoredLogged = true;
                std::cerr << "MAKO Renderer: present diagnostics: "
                             "operation=gamescope-limiter-ignored"
                          << " bridge=" << content->second->diagnosticId
                          << " timing_protocol=" << content->second->timingVersion
                          << " limiter_hz=" << limiterHz
                          << " refresh_hz=" << refreshRate
                          << " reason=adaptive-keeps-refresh-spacing"
                          << " action=use-base-fps-cap-or-fixed\n";
            }
        }
        slot = content->second->presentTimeline.schedule(
            now, outputRate, refreshRate, outputBatchSize, generationEnabled, sourceDeadline);
        if (!slot)
            return impl->failure(*found->second, content->second.get(), surface, swapchain,
                VK_ERROR_SURFACE_LOST_KHR, "invalid-timeline", "present");
        if (slot->realignmentStarted > OrderedPresentTimeline::Clock::duration::zero() &&
                present_diagnostics::enabled()) {
            std::cerr << "MAKO Renderer: present diagnostics: operation=gamescope-bridge-realign"
                      << " bridge=" << content->second->diagnosticId
                      << " removed_ms=" << std::chrono::duration<double, std::milli>(
                            slot->realignmentStarted).count()
                      << " refresh_hz=" << refreshRate
                      << " timing_protocol=" << content->second->timingVersion << '\n';
        }
        // No GPU-idle wait and no adapter lock held during backpressure.
        lock.unlock();
        std::this_thread::sleep_until(slot->submitAt);
        lock.lock();
        found = impl->surfaces.find(surface);
        if (found == impl->surfaces.end())
            return VK_ERROR_SURFACE_LOST_KHR;
        content = found->second->contents.find(swapchain);
        if (content == found->second->contents.end())
            return impl->failure(*found->second, nullptr, surface, swapchain,
                VK_ERROR_SURFACE_LOST_KHR, "missing-swapchain", "present-after-wait");
        const auto afterWait = impl->dispatch(*found->second, content->second.get(),
            surface, swapchain, "present-after-wait");
        if (afterWait != VK_SUCCESS)
            return afterWait;
    }
    wl_argument args[2]{{.u = found->second->server}, {.u = found->second->window}};
    impl->marshal(content->second->proxy, 1, nullptr, 1, 0, args);
    if (content->second->compositorPresentMode) {
        wl_argument mode{
            .u = static_cast<uint32_t>(
                *content->second->compositorPresentMode
            ),
        };
        impl->marshal(content->second->proxy, 3, nullptr, 1, 0, &mode);
    }
    if (slot) {
        const auto ns = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                slot->presentAt.time_since_epoch()).count());
        auto& state = *content->second;
        if (state.timingVersion >= 2) {
            if (++state.presentId == 0)
                ++state.presentId; // Zero disarms timing rather than identifying a frame.
            wl_argument timing[5]{
                {.u = static_cast<uint32_t>(state.presentId >> 32)},
                {.u = static_cast<uint32_t>(state.presentId)},
                {.u = static_cast<uint32_t>(ns >> 32)},
                {.u = static_cast<uint32_t>(ns)},
                {.u = 0}, // Absolute CLOCK_MONOTONIC deadline, including under VRR.
            };
            impl->marshal(state.proxy, 6, nullptr, 2, 0, timing);
        } else {
            state.presentId = static_cast<uint32_t>(state.presentId + 1);
            wl_argument timing[3]{
                {.u = static_cast<uint32_t>(state.presentId)},
                {.u = static_cast<uint32_t>(ns >> 32)},
                {.u = static_cast<uint32_t>(ns)},
            };
            impl->marshal(state.proxy, 5, nullptr, 1, 0, timing);
        }
        const auto submittedAt = OrderedPresentTimeline::Clock::now();
        if (state.timingVersion >= 2)
            state.presentTimeline.submittedTiming(state.presentId, slot->presentAt, submittedAt);
        else
            state.presentTimeline.submitted(static_cast<uint32_t>(state.presentId),
                slot->presentAt, submittedAt);
        if (content->second->timing) {
            const auto nanos = [](const auto time) {
                return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                    time.time_since_epoch()).count());
            };
            const auto now = nanos(submittedAt);
            auto& diagnostics = *content->second->timing;
            diagnostics.request(content->second->presentId, ns, now, nanos(slot->submitAt));
            if (const auto window = diagnostics.take(now))
                present_diagnostics::logBridgeTiming(content->second->diagnosticId,
                    swapchain, *window, diagnostics.outstanding(), state.refreshCycleNs,
                    state.timingVersion, state.refreshIntervalNs);
        }
    }
    if (impl->flush() < 0 && errno != EAGAIN)
        return impl->failure(*found->second, content->second.get(), surface, swapchain,
            VK_ERROR_SURFACE_LOST_KHR, "flush-failed", "present", errno);
    if (scheduledDeadline)
        *scheduledDeadline = slot
            ? std::optional{slot->presentAt} : std::nullopt;
    if (generatedLeadReady)
        *generatedLeadReady = slot
            ? std::optional{slot->generatedLeadReady} : std::nullopt;
    return VK_SUCCESS;
}
