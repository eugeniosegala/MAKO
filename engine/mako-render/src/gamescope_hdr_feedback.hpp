/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "presentation_policy.hpp"

#include <algorithm>
#include <chrono>
#include <charconv>
#include <memory>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mako::layer {

    [[nodiscard]] inline std::optional<bool> gamescopeBooleanFeedback(
            const std::optional<uint32_t> value) noexcept {
        if (!value || *value > 1)
            return std::nullopt;
        return *value != 0;
    }

    [[nodiscard]] inline std::optional<uint32_t> gamescopeApplicationId(
            const std::string_view value) {
        if (value.empty())
            return std::nullopt;
        uint32_t id{};
        const auto result = std::from_chars(value.data(), value.data() + value.size(), id);
        if (result.ec != std::errc{} || result.ptr != value.data() + value.size() ||
                id == 0 || id == 769)
            return std::nullopt;
        return id;
    }

    /// SteamGameId is either a plain Steam app or a packed shortcut CGameID.
    /// A shortcut has type 2 and no app in its low word; its high word is the
    /// Gamescope app identity. Reject other types rather than truncating them.
    [[nodiscard]] inline std::optional<uint32_t> gamescopeSteamGameId(
            const std::string_view value) {
        if (value.empty())
            return std::nullopt;
        uint64_t id{};
        const auto result = std::from_chars(value.data(), value.data() + value.size(), id);
        if (result.ec != std::errc{} || result.ptr != value.data() + value.size())
            return std::nullopt;
        if (id <= 0x00ffffff)
            return gamescopeApplicationId(value);
        const auto shortcut = static_cast<uint32_t>(id >> 32);
        if ((id & 0xffffffff) != 0x02000000 || (shortcut & 0x80000000) == 0)
            return std::nullopt;
        return shortcut;
    }

    struct GamescopeApplicationIdentityHints {
        std::string_view steamAppId;
        std::string_view compatAppId;
        std::string_view steamGameId;
        std::string_view umuSteamGameId;
    };

    /// Resolve once at process startup. UMU preserves the Steam launch identity
    /// before replacing the normal IDs with its store ID or prefix hash.
    [[nodiscard]] inline std::optional<uint32_t> resolveGamescopeApplicationId(
            const GamescopeApplicationIdentityHints& hints) {
        if (const auto id = gamescopeSteamGameId(hints.umuSteamGameId))
            return id;
        if (const auto id = gamescopeApplicationId(hints.steamAppId))
            return id;
        if (const auto id = gamescopeApplicationId(hints.compatAppId))
            return id;
        return gamescopeSteamGameId(hints.steamGameId);
    }

    /// Gamescope identifies Steam's UI as app 769. Missing/empty properties,
    /// another game, and unidentifiable launchers are NOT menu evidence.
    [[nodiscard]] inline std::optional<bool> classifyGamescopeFocus(
            const std::optional<uint32_t> applicationId,
            const std::optional<uint32_t> inputApp,
            const std::optional<uint32_t> graphicsApp) {
        if (!applicationId || !inputApp || !graphicsApp)
            return std::nullopt;
        if (*inputApp == *applicationId && *graphicsApp == *applicationId)
            return true;
        if (*inputApp == 769 && (*graphicsApp == *applicationId || *graphicsApp == 769))
            return false;
        return std::nullopt;
    }

    /// Debounce on the existing background reader, even when the game stops
    /// presenting. Unknown/stale evidence breaks the open/close chain.
    class GamescopeFocusTracker {
    public:
        [[nodiscard]] GamescopeFocusFeedback observe(
                const GamescopeFocusFeedback::Clock::time_point now,
                const std::optional<bool> focused) {
            if (!this->feedback.fresh(now) || !focused) {
                const auto sequence = this->feedback.returnSequence;
                this->feedback = {};
                this->feedback.returnSequence = sequence;
                this->candidate.reset();
            }
            this->feedback.sampledAt = now;
            if (!focused)
                return this->feedback;
            if (this->candidate != focused) {
                this->candidate = focused;
                this->candidateSince = now;
            }
            if (now - this->candidateSince >= std::chrono::milliseconds{250} &&
                    this->feedback.gameFocused != focused) {
                if (!*focused) {
                    this->feedback.openedAt = this->candidateSince;
                    this->feedback.returnedAt.reset();
                } else if (this->feedback.gameFocused == false) {
                    this->feedback.returnedAt = now;
                    ++this->feedback.returnSequence;
                }
                this->feedback.gameFocused = focused;
            }
            return this->feedback;
        }
    private:
        GamescopeFocusFeedback feedback;
        std::optional<bool> candidate;
        GamescopeFocusFeedback::Clock::time_point candidateSince{};
    };

    /// Conservative process-start hint used only for safety gates that must
    /// fail closed before X11 feedback can confirm compositor identity.
    [[nodiscard]] bool gamescopeProcessEnvironmentHint();

    /// Diagnostic-only `key=value` fields for the variables behind the
    /// process hint plus Steam session indicators the identity check does not
    /// use. Explains an unidentified Gamescope session in a tester's log.
    [[nodiscard]] std::string gamescopeEnvironmentEvidence();

    /// Bound the root property names an unidentified display exposes to its
    /// GAMESCOPE_* entries: "<count>:<sorted names>", at most `limit` names
    /// followed by "+<rest>", or "0:(none)".
    [[nodiscard]] inline std::string describeGamescopeRootProperties(
            std::vector<std::string> names, const size_t limit = 16) {
        std::erase_if(names, [](const std::string& name) {
            return !name.starts_with("GAMESCOPE_") ||
                !std::ranges::all_of(name, [](const char value) {
                    return (value >= 'A' && value <= 'Z') ||
                        (value >= '0' && value <= '9') || value == '_';
                });
        });
        std::ranges::sort(names);
        names.erase(std::unique(names.begin(), names.end()), names.end());
        if (names.empty())
            return "0:(none)";
        std::string result = std::to_string(names.size()) + ":";
        for (size_t index = 0; index < names.size() && index < limit; ++index) {
            if (index)
                result += ',';
            result += names[index];
        }
        if (names.size() > limit)
            result += ",+" + std::to_string(names.size() - limit);
        return result;
    }

    struct GamescopeHdrFeedbackSample {
        std::optional<bool> active;
        std::optional<uint32_t> refreshHz;
        GamescopePresentationFeedback presentation;
        std::optional<bool> outputHdrEnabled;
        bool appHdrMetadataPresent{false};
        bool gamescopeDetected{false};
        std::optional<uint32_t> gamescopePid;
        std::optional<uint32_t> xwaylandServerId;
        std::optional<uint32_t> outputWidth;
        std::optional<uint32_t> outputHeight;
        std::string status;
        std::string activationSource;
        std::string display;
        std::string resolverStatus;
        std::string resolverCandidates;
        /// describeGamescopeRootProperties() for the selected display when it
        /// lacked Gamescope identity and the reader was asked to describe it;
        /// "unavailable" when X11 cannot list root properties; otherwise empty.
        std::string rootGamescopeProperties;
        GamescopeFocusFeedback focus;
    };

    struct GamescopePresentationTarget {
        uint32_t width{0};
        uint32_t height{0};

        bool operator==(const GamescopePresentationTarget&) const = default;
    };

    /// Server zero owns Gamescope's real presentation dimensions. Treat the
    /// X11 root geometry as an output ceiling only after the same resolver
    /// that owns HDR and refresh feedback has proven Gamescope identity.
    [[nodiscard]] inline std::optional<GamescopePresentationTarget>
    confirmedGamescopePresentationTarget(
            const GamescopeHdrFeedbackSample& sample) {
        if (!sample.gamescopeDetected || !sample.xwaylandServerId ||
                *sample.xwaylandServerId != 0 || !sample.outputWidth ||
                !sample.outputHeight || *sample.outputWidth == 0 ||
                *sample.outputHeight == 0) {
            return std::nullopt;
        }
        return GamescopePresentationTarget{
            .width = *sample.outputWidth,
            .height = *sample.outputHeight,
        };
    }

    /// Keep compositor feedback responsive when Gamescope is present, but do
    /// not wake an ordinary desktop Vulkan process four times per second just
    /// because it has an X11 display. The idle probe preserves late discovery
    /// without making non-Gamescope monitoring a hot background loop.
    [[nodiscard]] inline std::chrono::milliseconds
    gamescopeFeedbackPollInterval(
            const bool environmentHint,
            const bool gamescopeDetected) {
        return environmentHint || gamescopeDetected
            ? std::chrono::milliseconds{250}
            : std::chrono::milliseconds{1'000};
    }

    struct GamescopeHdrActivationEvidence {
        std::optional<bool> appWantsHdr;
        std::optional<bool> outputHdrEnabled;
        bool appHdrMetadataPresent{false};
        bool hdrExposureDisabled{false};
        bool gamescopeDetected{false};
    };

    struct GamescopeHdrActivationDecision {
        std::optional<bool> active;
        std::string_view source{"unavailable"};
    };

    /// Resolve application HDR only from application-owned evidence. The
    /// compositor output being HDR-capable is deliberately diagnostic only:
    /// it tells us Gamescope may expose HDR formats, not that this game selected
    /// one. Treating output capability as application intent caused 10-bit SDR
    /// swapchains to enter the HDR pipeline before the game opted into HDR.
    [[nodiscard]] inline GamescopeHdrActivationDecision
    decideGamescopeHdrActivation(
            const GamescopeHdrActivationEvidence& evidence) {
        if (evidence.hdrExposureDisabled)
            return {.active = false, .source = "hdr-exposure-disabled"};
        if (evidence.appWantsHdr)
            return {
                .active = evidence.appWantsHdr,
                .source = "gamescope-app-colorspace",
            };
        if (evidence.appHdrMetadataPresent)
            return {.active = true, .source = "gamescope-app-hdr-metadata"};
        return {};
    }

    /// Decide which feedback can safely select the colour pipeline before the
    /// first swapchain is created. Gamescope's per-application properties can
    /// still describe the previously held commit during process startup, so
    /// Gamescope-managed values retain the normal settling delay. Explicitly
    /// blocked exposure is conclusively SDR; non-Gamescope explicit HDR colour
    /// spaces remain directly classifiable from VkSwapchainCreateInfoKHR.
    [[nodiscard]] inline std::optional<bool>
    initialGamescopeHdrActivation(
            const GamescopeHdrFeedbackSample& sample) {
        if (sample.status == "hdr-exposure-disabled")
            return sample.active;
        if (!sample.gamescopeDetected)
            return sample.active;
        return std::nullopt;
    }

    struct GamescopeXwaylandDisplay {
        std::string display;
        std::optional<uint32_t> gamescopePid;
        std::optional<uint32_t> serverId;
    };

    /// Choose Gamescope's server-zero Xwayland display from displays belonging
    /// to the same compositor process as the game's current display.
    [[nodiscard]] inline std::optional<std::string> selectGamescopeRootDisplay(
            const GamescopeXwaylandDisplay& current,
            const std::vector<GamescopeXwaylandDisplay>& candidates) {
        if (!current.gamescopePid || !current.serverId)
            return std::nullopt;
        if (*current.serverId == 0)
            return current.display;

        const auto candidate = std::ranges::find_if(candidates,
            [&current](const GamescopeXwaylandDisplay& value) {
                return value.gamescopePid == current.gamescopePid &&
                    value.serverId && *value.serverId == 0;
            });
        if (candidate == candidates.end())
            return std::nullopt;
        return candidate->display;
    }

    /// Monitors Gamescope's application-HDR feedback without adding a
    /// mandatory X11 link-time dependency or an X11 round trip to the frame
    /// presentation path.
    class GamescopeHdrFeedbackReader {
    public:
        /// `describeUnidentifiedRoot` lists an unidentified display's
        /// GAMESCOPE_* root properties for diagnostics; off adds no X11 work.
        explicit GamescopeHdrFeedbackReader(
            const PresentationEnvironmentPolicy& presentationEnvironment,
            bool describeUnidentifiedRoot = false
        );
        ~GamescopeHdrFeedbackReader();

        GamescopeHdrFeedbackReader(const GamescopeHdrFeedbackReader&) = delete;
        GamescopeHdrFeedbackReader& operator=(const GamescopeHdrFeedbackReader&) = delete;
        GamescopeHdrFeedbackReader(GamescopeHdrFeedbackReader&&) noexcept;
        GamescopeHdrFeedbackReader& operator=(GamescopeHdrFeedbackReader&&) noexcept;

        // Only Partitioned needs the per-app reading. The existing monitor
        // samples it alongside verified Gamescope feedback, never in present.
        using SteamLimitReader = std::optional<uint32_t> (*)(uint32_t appId);
        void setSteamLimitReader(SteamLimitReader reader) noexcept;

        /// Return the latest sample collected by the background monitor.
        [[nodiscard]] std::optional<bool> sample() const;

        /// Return the value plus a stable diagnostic reason. This makes an
        /// unavailable feedback path distinguishable from confirmed SDR.
        [[nodiscard]] GamescopeHdrFeedbackSample diagnosticSample() const;

        /// Surface-creation fallback for game Xwayland servers that lack the
        /// output property. Reuse the root resolver and revalidate identity;
        /// never infer capability from another compositor or application HDR.
        [[nodiscard]] std::optional<bool> queryOutputHdrEnabled(uint32_t gamescopePid);

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };

}
