/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "gamescope_hdr_feedback.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <mutex>
#include <optional>
#include <sstream>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#if defined(__linux__)
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <dlfcn.h>
#endif

using namespace mako::layer;

namespace {
    bool gamescopeHdrFeedbackMayChange() {
        const char* display = std::getenv("DISPLAY");
        return display && *display;
    }

    constexpr char gamescopePidProperty[] = "GAMESCOPE_PID";
    constexpr char gamescopeServerIdProperty[] = "GAMESCOPE_XWAYLAND_SERVER_ID";
    constexpr char gamescopeHdrProperty[] =
        "GAMESCOPE_COLOR_APP_WANTS_HDR_FEEDBACK";
    constexpr char gamescopeHdrMetadataProperty[] =
        "GAMESCOPE_COLOR_APP_HDR_METADATA_FEEDBACK";
    constexpr char gamescopeHdrOutputProperty[] =
        "GAMESCOPE_HDR_OUTPUT_FEEDBACK";
    constexpr char gamescopeRefreshProperty[] =
        "GAMESCOPE_DISPLAY_REFRESH_RATE_FEEDBACK";
    constexpr char gamescopeVrrEnabledProperty[] = "GAMESCOPE_VRR_ENABLED";
    constexpr char gamescopeVrrCapableProperty[] = "GAMESCOPE_VRR_CAPABLE";
    constexpr char gamescopeVrrActiveProperty[] = "GAMESCOPE_VRR_FEEDBACK";
    constexpr char gamescopeAllowTearingProperty[] =
        "GAMESCOPE_ALLOW_TEARING";
    constexpr char gamescopeLimiterProperty[] = "GAMESCOPE_LIMITER_FEEDBACK";

}

bool mako::layer::gamescopeProcessEnvironmentHint() {
    const char* gamescopeDisplay = std::getenv("GAMESCOPE_WAYLAND_DISPLAY");
    if (gamescopeDisplay && *gamescopeDisplay)
        return true;
    return environmentFlagEnabled(std::getenv("ENABLE_GAMESCOPE_WSI")) ||
        environmentFlagEnabled(std::getenv("STEAM_GAMESCOPE_HDR_SUPPORTED"));
}

std::string mako::layer::gamescopeEnvironmentEvidence() {
    const auto present = [](const char* name) {
        const char* value = std::getenv(name);
        return value && *value ? "1" : "0";
    };
    const auto enabled = [](const char* name) {
        return environmentFlagEnabled(std::getenv(name)) ? "1" : "0";
    };
    std::string desktop;
    if (const char* value = std::getenv("XDG_CURRENT_DESKTOP")) {
        for (const char character : std::string_view(value).substr(0, 32))
            if ((character >= 'A' && character <= 'Z') ||
                    (character >= 'a' && character <= 'z') ||
                    (character >= '0' && character <= '9') ||
                    character == ':' || character == '_' || character == '-')
                desktop += character;
    }
    return std::string("env_gamescope_wayland_display=") +
        present("GAMESCOPE_WAYLAND_DISPLAY") +
        " env_enable_gamescope_wsi=" + enabled("ENABLE_GAMESCOPE_WSI") +
        " env_steam_gamescope_hdr_supported=" +
        enabled("STEAM_GAMESCOPE_HDR_SUPPORTED") +
        " env_steam_gamepad_ui=" + enabled("SteamGamepadUI") +
        " env_steam_deck=" + enabled("SteamDeck") +
        " xdg_current_desktop=" + (desktop.empty() ? "(unset)" : desktop);
}

struct GamescopeHdrFeedbackReader::Impl {
    Impl(const PresentationEnvironmentPolicy& presentationEnvironment,
            const bool describeUnidentifiedRoot) :
        presentationEnvironment(presentationEnvironment),
        describeUnidentifiedRoot(describeUnidentifiedRoot) {}

    const PresentationEnvironmentPolicy presentationEnvironment;
    const bool describeUnidentifiedRoot;
    std::mutex displayMutex;
    std::mutex sampleMutex;
    GamescopeHdrFeedbackSample latestSample;
    std::jthread monitor;
    std::mutex monitorWaitMutex;
    std::condition_variable monitorWake;
    GamescopeFocusTracker focusTracker;
    std::atomic<SteamLimitReader> steamLimitReader{nullptr};
    std::optional<uint32_t> focusGamescopePid;
    const std::optional<uint32_t> applicationId = [] {
        const auto environment = [](const char* name) -> std::string_view {
            const char* value = std::getenv(name);
            return value ? value : "";
        };
        return resolveGamescopeApplicationId({
            .steamAppId = environment("SteamAppId"),
            .compatAppId = environment("STEAM_COMPAT_APP_ID"),
            .steamGameId = environment("SteamGameId"),
            .umuSteamGameId = environment("UMU_STEAM_GAME_ID"),
        });
    }();

#if defined(__linux__)
    bool readsHdrFeedback() const {
        return !this->presentationEnvironment.hdrExposureDisabled &&
            !this->presentationEnvironment.gamescopeWsiDisabled;
    }

    void* library{nullptr};
    Display* display{nullptr};
    Atom feedbackAtom{None};
    Window root{None};
    std::string selectedDisplayName;
    std::string resolverStatus{"not-attempted"};
    std::string resolverCandidates;
    std::optional<uint32_t> observedGamescopePid;
    std::optional<uint32_t> observedServerId;
    std::chrono::steady_clock::time_point nextDiscoveryAttempt{};
    bool symbolsResolved{false};
    decltype(&XOpenDisplay) openDisplay{nullptr};
    decltype(&XCloseDisplay) closeDisplay{nullptr};
    decltype(&XInternAtom) internAtom{nullptr};
    decltype(&XDefaultRootWindow) defaultRootWindow{nullptr};
    decltype(&XGetWindowAttributes) getWindowAttributes{nullptr};
    decltype(&XGetWindowProperty) getWindowProperty{nullptr};
    decltype(&XFree) freeData{nullptr};
    // Optional diagnostic symbols: identity never depends on them.
    decltype(&XListProperties) listProperties{nullptr};
    decltype(&XGetAtomNames) getAtomNames{nullptr};
    bool rootPropertiesListed{false};
    std::string rootGamescopeProperties;

    template<typename Function>
    bool resolve(Function& function, const char* name) {
        function = reinterpret_cast<Function>(dlsym(this->library, name));
        return function != nullptr;
    }

    std::optional<uint32_t> readCardinal(Display* sourceDisplay,
            const Window sourceRoot, const char* propertyName) {
        const Atom property = this->internAtom(
            sourceDisplay, propertyName, True
        );
        if (property == None)
            return std::nullopt;

        Atom actualType{None};
        int actualFormat{};
        unsigned long itemCount{};
        unsigned long bytesAfter{};
        unsigned char* data{nullptr};
        const int result = this->getWindowProperty(
            sourceDisplay, sourceRoot, property, 0, 1, False, XA_CARDINAL,
            &actualType, &actualFormat, &itemCount, &bytesAfter, &data
        );
        std::optional<uint32_t> value;
        if (result == Success && actualType == XA_CARDINAL &&
                actualFormat == 32 && itemCount == 1 && bytesAfter == 0 && data) {
            value = static_cast<uint32_t>(
                *reinterpret_cast<const unsigned long*>(data)
            );
        }
        if (data)
            this->freeData(data);
        return value;
    }

    bool hasCardinalData(Display* sourceDisplay,
            const Window sourceRoot, const char* propertyName) {
        const Atom property = this->internAtom(
            sourceDisplay, propertyName, True
        );
        if (property == None)
            return false;

        Atom actualType{None};
        int actualFormat{};
        unsigned long itemCount{};
        unsigned long bytesAfter{};
        unsigned char* data{nullptr};
        const int result = this->getWindowProperty(
            sourceDisplay, sourceRoot, property, 0, 64, False, XA_CARDINAL,
            &actualType, &actualFormat, &itemCount, &bytesAfter, &data
        );
        const bool present = result == Success &&
            actualType == XA_CARDINAL && actualFormat == 32 &&
            itemCount > 0 && data;
        if (data)
            this->freeData(data);
        return present;
    }

    GamescopeXwaylandDisplay identifyDisplay(
            const std::string& name, Display* candidateDisplay) {
        const Window candidateRoot = this->defaultRootWindow(candidateDisplay);
        return {
            .display = name,
            .gamescopePid = this->readCardinal(
                candidateDisplay, candidateRoot, gamescopePidProperty
            ),
            .serverId = this->readCardinal(
                candidateDisplay, candidateRoot, gamescopeServerIdProperty
            ),
        };
    }

    /// Two X11 round trips, once per process, only for a display without
    /// Gamescope identity and only when the owner asked for the description
    /// (present diagnostics): shows which GAMESCOPE_* markers it did expose.
    std::string listRootGamescopeProperties() {
        if (!this->listProperties || !this->getAtomNames)
            return "unavailable";
        int count = 0;
        Atom* atoms = this->listProperties(this->display, this->root, &count);
        if (!atoms)
            return count == 0 ? describeGamescopeRootProperties({}) : "unavailable";
        constexpr int maximumProperties = 4096;
        const int listed = std::clamp(count, 0, maximumProperties);
        std::vector<char*> raw(static_cast<size_t>(listed), nullptr);
        std::vector<std::string> names;
        if (listed > 0) {
            // A failed lookup leaves its entry null; keep the names returned.
            static_cast<void>(this->getAtomNames(this->display, atoms, listed, raw.data()));
            for (char* name : raw) {
                if (!name)
                    continue;
                names.emplace_back(name);
                this->freeData(name);
            }
        }
        this->freeData(atoms);
        return describeGamescopeRootProperties(std::move(names));
    }

    std::vector<std::string> localDisplayCandidates() {
        std::vector<std::string> candidates;
        std::error_code error;
        const std::filesystem::path socketDirectory{"/tmp/.X11-unix"};
        for (std::filesystem::directory_iterator it(socketDirectory, error), end;
                !error && it != end; it.increment(error)) {
            const std::string filename = it->path().filename().string();
            if (filename.size() <= 1 || filename.front() != 'X' ||
                    !std::ranges::all_of(filename.substr(1),
                        [](const char value) { return value >= '0' && value <= '9'; }))
                continue;
            candidates.emplace_back(":" + filename.substr(1));
        }
        std::ranges::sort(candidates);
        candidates.erase(std::unique(candidates.begin(), candidates.end()),
            candidates.end());
        return candidates;
    }

    std::vector<std::string> displayProbeCandidates(
            const std::string& currentName) {
        auto candidates = this->localDisplayCandidates();

        // Pressure Vessel may expose an Xwayland socket through the abstract
        // namespace without mirroring every sibling in /tmp/.X11-unix. Probe
        // the small range Gamescope normally allocates as well as the sockets
        // visible in the filesystem. XOpenDisplay still performs all normal
        // Xauthority checks, so an unrelated display cannot be selected unless
        // its Gamescope PID also matches the game's current display.
        constexpr uint32_t maximumProbeDisplay = 15;
        for (uint32_t index = 0; index <= maximumProbeDisplay; index++)
            candidates.emplace_back(":" + std::to_string(index));
        candidates.push_back(currentName);

        std::ranges::sort(candidates);
        candidates.erase(std::unique(candidates.begin(), candidates.end()),
            candidates.end());
        return candidates;
    }

    std::string describeCandidates(
            const std::vector<GamescopeXwaylandDisplay>& candidates) {
        std::ostringstream description;
        bool first = true;
        for (const auto& candidate : candidates) {
            if (!first)
                description << ',';
            first = false;
            description << candidate.display << "(pid=";
            if (candidate.gamescopePid)
                description << *candidate.gamescopePid;
            else
                description << "unset";
            description << ",server=";
            if (candidate.serverId)
                description << *candidate.serverId;
            else
                description << "unset";
            description << ')';
        }
        return first ? "none" : description.str();
    }

    void closeSelectedDisplay() {
        if (this->display && this->closeDisplay)
            this->closeDisplay(this->display);
        this->display = nullptr;
        this->root = None;
        this->feedbackAtom = None;
        this->selectedDisplayName.clear();
    }

    bool initialize() {
        if (this->display)
            return this->root != None;

        const auto now = std::chrono::steady_clock::now();
        if (now < this->nextDiscoveryAttempt)
            return false;
        constexpr auto discoveryRetryInterval = std::chrono::seconds(1);
        this->nextDiscoveryAttempt = now + discoveryRetryInterval;
        this->observedGamescopePid.reset();
        this->observedServerId.reset();
        this->resolverCandidates.clear();

        if (!this->library)
            this->library = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
        if (!this->library) {
            this->resolverStatus = "x11-library-unavailable";
            return false;
        }

        if (!this->symbolsResolved) {
            const bool resolved =
                this->resolve(this->openDisplay, "XOpenDisplay") &&
                this->resolve(this->closeDisplay, "XCloseDisplay") &&
                this->resolve(this->internAtom, "XInternAtom") &&
                this->resolve(
                    this->defaultRootWindow, "XDefaultRootWindow"
                ) &&
                this->resolve(
                    this->getWindowAttributes, "XGetWindowAttributes"
                ) &&
                this->resolve(
                    this->getWindowProperty, "XGetWindowProperty"
                ) &&
                this->resolve(this->freeData, "XFree");
            static_cast<void>(this->resolve(this->listProperties, "XListProperties"));
            static_cast<void>(this->resolve(this->getAtomNames, "XGetAtomNames"));
            if (!resolved) {
                this->resolverStatus = "x11-symbol-resolution-failed";
                return false;
            }
            this->symbolsResolved = true;
        }

        Display* currentDisplay = this->openDisplay(nullptr);
        if (!currentDisplay) {
            this->resolverStatus = "current-display-open-failed";
            return false;
        }

        const char* currentNameValue = std::getenv("DISPLAY");
        const std::string currentName = currentNameValue ? currentNameValue : "";
        const auto currentIdentity = this->identifyDisplay(
            currentName, currentDisplay
        );
        this->observedGamescopePid = currentIdentity.gamescopePid;
        this->observedServerId = currentIdentity.serverId;
        const bool currentIsGamescope = currentIdentity.gamescopePid &&
            currentIdentity.serverId;
        const bool currentNeedsRoot = currentIsGamescope &&
            *currentIdentity.serverId != 0;
        const bool needsCandidateProbe = currentNeedsRoot ||
            (!currentIsGamescope && gamescopeProcessEnvironmentHint());

        std::vector<GamescopeXwaylandDisplay> candidateIdentities;
        std::vector<std::pair<std::string, Display*>> candidateConnections;
        if (needsCandidateProbe) {
            for (const auto& candidateName :
                    this->displayProbeCandidates(currentName)) {
                if (candidateName == currentName)
                    continue;
                Display* candidateDisplay =
                    this->openDisplay(candidateName.c_str());
                if (!candidateDisplay)
                    continue;
                candidateIdentities.push_back(this->identifyDisplay(
                    candidateName, candidateDisplay
                ));
                candidateConnections.emplace_back(
                    candidateName, candidateDisplay
                );
            }
        }
        this->resolverCandidates = this->describeCandidates(
            candidateIdentities
        );

        const auto rootDisplayName = selectGamescopeRootDisplay(
            currentIdentity, candidateIdentities
        );
        if (rootDisplayName && *rootDisplayName != currentName) {
            const auto connection = std::ranges::find_if(candidateConnections,
                [&rootDisplayName](const auto& value) {
                    return value.first == *rootDisplayName;
                });
            if (connection != candidateConnections.end()) {
                this->display = connection->second;
                connection->second = nullptr;
                this->closeDisplay(currentDisplay);
                currentDisplay = nullptr;
            }
        }

        if (!this->display && (currentNeedsRoot ||
                (!currentIsGamescope &&
                    gamescopeProcessEnvironmentHint()))) {
            this->resolverStatus = currentNeedsRoot
                ? "gamescope-root-display-unresolved"
                : "gamescope-current-identity-unavailable";
            if (currentDisplay)
                this->closeDisplay(currentDisplay);
            for (const auto& [name, connection] : candidateConnections) {
                static_cast<void>(name);
                if (connection)
                    this->closeDisplay(connection);
            }
            return false;
        }

        if (!this->display) {
            this->display = currentDisplay;
            currentDisplay = nullptr;
        }
        for (const auto& [name, connection] : candidateConnections) {
            static_cast<void>(name);
            if (connection)
                this->closeDisplay(connection);
        }

        this->root = this->defaultRootWindow(this->display);
        if (this->root == None) {
            this->resolverStatus = "x11-root-window-unavailable";
            this->closeSelectedDisplay();
            return false;
        }
        const auto selectedIdentity = this->identifyDisplay(
            rootDisplayName.value_or(currentName), this->display
        );
        this->selectedDisplayName = selectedIdentity.display;
        this->observedGamescopePid = selectedIdentity.gamescopePid;
        this->observedServerId = selectedIdentity.serverId;
        if (selectedIdentity.serverId && *selectedIdentity.serverId == 0) {
            this->resolverStatus = rootDisplayName &&
                    *rootDisplayName != currentName
                ? "gamescope-root-display-resolved"
                : "gamescope-root-display-current";
        } else {
            this->resolverStatus = "current-display-selected";
        }
        if (this->readsHdrFeedback())
            this->feedbackAtom = this->internAtom(
                this->display, gamescopeHdrProperty, True
            );
        return this->root != None;
    }

    GamescopeHdrFeedbackSample sampleOnce() {
        const char* displayName = std::getenv("DISPLAY");
        GamescopeHdrFeedbackSample sample{.display = displayName ? displayName : ""};
        if (!displayName || !*displayName) {
            sample.status = "display-environment-missing";
            return sample;
        }

        // DXVK_HDR is an exposure/capability signal, not an active-HDR
        // signal. A false capability does conclusively mean the game is SDR,
        // but still resolve Gamescope first: its identity, refresh budget and
        // WSI ownership remain relevant to SDR presentation.
        if (!this->initialize()) {
            sample.gamescopePid = this->observedGamescopePid;
            sample.xwaylandServerId = this->observedServerId;
            sample.gamescopeDetected = sample.gamescopePid.has_value() &&
                sample.xwaylandServerId.has_value();
            sample.status = this->resolverStatus;
            sample.resolverStatus = this->resolverStatus;
            sample.resolverCandidates = this->resolverCandidates;
            return sample;
        }

        sample.display = this->selectedDisplayName;
        sample.resolverStatus = this->resolverStatus;
        sample.resolverCandidates = this->resolverCandidates;
        sample.gamescopePid = this->readCardinal(
            this->display, this->root, gamescopePidProperty
        );
        sample.xwaylandServerId = this->readCardinal(
            this->display, this->root, gamescopeServerIdProperty
        );
        sample.gamescopeDetected = sample.gamescopePid.has_value() &&
            sample.xwaylandServerId.has_value();
        if (!sample.gamescopeDetected && this->describeUnidentifiedRoot) {
            if (!std::exchange(this->rootPropertiesListed, true))
                this->rootGamescopeProperties = this->listRootGamescopeProperties();
            sample.rootGamescopeProperties = this->rootGamescopeProperties;
        }

        // Do not remain attached to a stale or non-root Gamescope server. The
        // background monitor owns this X11 connection, so dropping it here is
        // independent of Vulkan presentation and the next bounded discovery
        // attempt is safe.
        if (sample.gamescopeDetected && *sample.xwaylandServerId != 0) {
            sample.status = "gamescope-selected-display-not-root";
            sample.resolverStatus = sample.status;
            this->resolverStatus = sample.status;
            this->closeSelectedDisplay();
            return sample;
        }
        if (sample.gamescopeDetected) {
            XWindowAttributes attributes{};
            if (this->getWindowAttributes(
                    this->display, this->root, &attributes) != 0 &&
                    attributes.width > 0 && attributes.height > 0) {
                sample.outputWidth = static_cast<uint32_t>(attributes.width);
                sample.outputHeight = static_cast<uint32_t>(attributes.height);
            }
        }
        sample.refreshHz = this->readCardinal(
            this->display, this->root, gamescopeRefreshProperty
        );
        if (sample.gamescopeDetected && sample.xwaylandServerId == 0) {
            sample.presentation.vrrEnabled = gamescopeBooleanFeedback(
                this->readCardinal(
                    this->display, this->root, gamescopeVrrEnabledProperty
                )
            );
            sample.presentation.vrrCapable = gamescopeBooleanFeedback(
                this->readCardinal(
                    this->display, this->root, gamescopeVrrCapableProperty
                )
            );
            sample.presentation.vrrActive = gamescopeBooleanFeedback(
                this->readCardinal(
                    this->display, this->root, gamescopeVrrActiveProperty
                )
            );
            sample.presentation.allowTearing = gamescopeBooleanFeedback(
                this->readCardinal(
                    this->display, this->root,
                    gamescopeAllowTearingProperty
                )
            );
            sample.presentation.limiterEnabled = this->readCardinal(
                this->display, this->root, gamescopeLimiterProperty) == 1;
        }
        if (sample.gamescopeDetected && sample.xwaylandServerId == 0 &&
                this->applicationId) {
            if (const auto readLimit = this->steamLimitReader.load(std::memory_order_relaxed))
                sample.presentation.steamFrameLimitFps = readLimit(*this->applicationId);
            const auto graphics = this->readCardinal(
                this->display, this->root, "GAMESCOPE_FOCUSED_APP_GFX");
            const auto input = this->readCardinal(
                this->display, this->root, "GAMESCOPE_FOCUSED_APP");
            // The properties are published separately. Reject a graphics
            // focus change during the read; debounce the coherent pair too.
            const auto graphicsAfter = this->readCardinal(
                this->display, this->root, "GAMESCOPE_FOCUSED_APP_GFX");
            if (graphics == graphicsAfter)
                sample.focus.gameFocused = classifyGamescopeFocus(
                    this->applicationId, input, graphics);
        }
        if (!this->readsHdrFeedback()) {
            // The isolated bridge classifies each original swapchain pair;
            // compositor-wide colour state cannot change that interpretation.
            // Retain refresh/focus/VRR monitoring without any HDR atom/query.
            sample.active = false;
            sample.activationSource = this->presentationEnvironment.hdrExposureDisabled
                ? "hdr-exposure-disabled" : "isolated-swapchain-colorspace";
            sample.status = sample.activationSource;
            return sample;
        }

        if (const auto outputHdr = this->readCardinal(
                this->display, this->root, gamescopeHdrOutputProperty)) {
            sample.outputHdrEnabled = *outputHdr != 0;
        }
        sample.appHdrMetadataPresent = this->hasCardinalData(
            this->display, this->root, gamescopeHdrMetadataProperty
        );

        std::optional<bool> appWantsHdr;
        if (this->feedbackAtom == None) {
            this->feedbackAtom = this->internAtom(
                this->display,
                gamescopeHdrProperty,
                True
            );
            if (this->feedbackAtom == None) {
                sample.status = "feedback-atom-unavailable";
            }
        }

        if (this->feedbackAtom != None) {
            Atom actualType{None};
            int actualFormat{};
            unsigned long itemCount{};
            unsigned long bytesAfter{};
            unsigned char* data{nullptr};
            const int result = this->getWindowProperty(
                this->display,
                this->root,
                this->feedbackAtom,
                0,
                1,
                False,
                XA_CARDINAL,
                &actualType,
                &actualFormat,
                &itemCount,
                &bytesAfter,
                &data
            );

            if (result == Success && actualType == XA_CARDINAL &&
                    actualFormat == 32 && itemCount == 1 && data) {
                const auto raw = *reinterpret_cast<const unsigned long*>(data);
                appWantsHdr = raw != 0;
                sample.status = "confirmed";
            } else if (result != Success) {
                sample.status = "property-read-failed";
            } else if (actualType == None || itemCount == 0) {
                sample.status = "feedback-property-unset";
            } else {
                sample.status = "feedback-property-invalid";
            }
            if (data)
                this->freeData(data);
        }

        const auto decision = decideGamescopeHdrActivation({
            .appWantsHdr = appWantsHdr,
            .outputHdrEnabled = sample.outputHdrEnabled,
            .appHdrMetadataPresent = sample.appHdrMetadataPresent,
            .gamescopeDetected = sample.gamescopeDetected,
        });
        sample.active = decision.active;
        sample.activationSource = decision.source;
        return sample;
    }
#else
    GamescopeHdrFeedbackSample sampleOnce() {
        return {
            .status = "unsupported-platform",
        };
    }
#endif

    void refresh() {
        const std::lock_guard displayLock(this->displayMutex);
        auto sample = this->sampleOnce();
        const auto now = std::chrono::steady_clock::now();
        if (this->focusGamescopePid != sample.gamescopePid) {
            static_cast<void>(this->focusTracker.observe(now, std::nullopt));
            this->focusGamescopePid = sample.gamescopePid;
        }
        sample.focus = this->focusTracker.observe(
            now, sample.focus.gameFocused);
        std::scoped_lock lock(this->sampleMutex);
        this->latestSample = sample;
    }

    std::chrono::milliseconds pollInterval() {
        std::scoped_lock lock(this->sampleMutex);
        return gamescopeFeedbackPollInterval(
            gamescopeProcessEnvironmentHint(),
            this->latestSample.gamescopeDetected
        );
    }

    void start() {
        // One synchronous startup read lets the first swapchain use the right
        // colour pipeline. All later X11 round trips stay off the presentation
        // thread.
        this->refresh();
        if (!gamescopeHdrFeedbackMayChange())
            return;

        this->monitor = std::jthread([this](const std::stop_token stop) {
            while (!stop.stop_requested()) {
                const auto interval = this->pollInterval();
                std::unique_lock waitLock(this->monitorWaitMutex);
                if (this->monitorWake.wait_for(
                        waitLock, interval,
                        [&stop] { return stop.stop_requested(); }))
                    break;
                waitLock.unlock();
                this->refresh();
            }
        });
    }

    ~Impl() {
        if (this->monitor.joinable()) {
            this->monitor.request_stop();
            this->monitorWake.notify_all();
            this->monitor.join();
        }
#if defined(__linux__)
        this->closeSelectedDisplay();
        if (this->library)
            dlclose(this->library);
#endif
    }
};

GamescopeHdrFeedbackReader::GamescopeHdrFeedbackReader(
        const PresentationEnvironmentPolicy& presentationEnvironment,
        const bool describeUnidentifiedRoot) :
    impl(std::make_unique<Impl>(presentationEnvironment, describeUnidentifiedRoot)) {
    this->impl->start();
}

GamescopeHdrFeedbackReader::~GamescopeHdrFeedbackReader() = default;
GamescopeHdrFeedbackReader::GamescopeHdrFeedbackReader(
    GamescopeHdrFeedbackReader&&) noexcept = default;
GamescopeHdrFeedbackReader& GamescopeHdrFeedbackReader::operator=(
    GamescopeHdrFeedbackReader&&) noexcept = default;

void GamescopeHdrFeedbackReader::setSteamLimitReader(SteamLimitReader reader) noexcept {
    this->impl->steamLimitReader.store(reader, std::memory_order_relaxed);
}

std::optional<bool> GamescopeHdrFeedbackReader::sample() const {
    std::scoped_lock lock(this->impl->sampleMutex);
    return this->impl->latestSample.active;
}

GamescopeHdrFeedbackSample
GamescopeHdrFeedbackReader::diagnosticSample() const {
    std::scoped_lock lock(this->impl->sampleMutex);
    return this->impl->latestSample;
}

std::optional<bool> GamescopeHdrFeedbackReader::queryOutputHdrEnabled(
        const uint32_t gamescopePid) {
    if (this->impl->presentationEnvironment.hdrExposureDisabled || gamescopePid == 0)
        return std::nullopt;
#if defined(__linux__)
    const std::lock_guard lock(this->impl->displayMutex);
    if (!this->impl->initialize())
        return std::nullopt;
    const auto matches = [&] {
        const auto identity = this->impl->identifyDisplay(
            this->impl->selectedDisplayName, this->impl->display);
        return identity.gamescopePid == gamescopePid && identity.serverId == 0;
    };
    if (!matches())
        return std::nullopt;
    const auto value = gamescopeBooleanFeedback(this->impl->readCardinal(
        this->impl->display, this->impl->root, gamescopeHdrOutputProperty));
    return matches() ? value : std::nullopt;
#else
    return std::nullopt;
#endif
}
