/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "performance_overlay.hpp"
#include "overlay_font.hpp"
#include "shaders/overlay_blend_spirv.hpp"
#include "mako-common/configuration/vkbasalt.hpp"
#include "mako-common/helpers/errors.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iostream>
#include <utility>

namespace mako::layer {
namespace overlay_detail {
namespace {

    using Clock = std::chrono::steady_clock;

    constexpr uint32_t panelBackground = 0x0f1720;
    // Header divider and graph frame: rgba(153, 180, 207, .4) over the panel
    // background, as in the Decky editor. Panels have no outer border.
    constexpr uint32_t panelBorder = 0x465666;
    constexpr uint32_t graphBackground = 0x0c131b;
    constexpr uint32_t graphGuide = 0x263443;
    constexpr uint32_t realBar = 0x14507f;
    constexpr double sdrReferenceWhiteNits = 203.0;

    uint32_t toneColour(const Tone tone) noexcept {
        switch (tone) {
            case Tone::Label: return 0xaebac6;
            case Tone::Value: return 0xf2f5f8;
            case Tone::Muted: return 0x7f8c99;
            case Tone::Accent: return 0x1a9fff;
            case Tone::Elevated: return 0xffd27d;
            case Tone::Warning: return 0xffbdad;
            case Tone::Real: return 0x4db4ff;
            case Tone::Output: return 0x9ee6b8;
            case Tone::Gpu: return 0x74dedc;
            case Tone::Memory: return 0xc6b5fb;
            case Tone::Cpu: return 0xf0ade1;
        }
        return 0xf2f5f8;
    }

    Tone readingTone(const double value, const double elevated, const double high,
            const Tone normal) noexcept {
        if (value >= high)
            return Tone::Warning;
        if (value >= elevated)
            return Tone::Elevated;
        return normal;
    }

    /// Locale-independent formatting: games may change LC_NUMERIC.
    std::string fixed(const double value, const int precision) {
        std::array<char, 32> buffer{};
        const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(),
            std::isfinite(value) ? value : 0.0, std::chars_format::fixed, precision);
        return std::string(buffer.data(), result.ptr);
    }

    std::string whole(const double value) {
        return fixed(std::round(value), 0);
    }

    struct PartitionedLabel {
        uint32_t realFps;
        std::string factor;

        std::string policy() const {
            return "Partitioned " + std::to_string(realFps) + " · " + factor;
        }
    };

    // Match the editors' split. The saved multiplier caps the output, while
    // Delivery reports the frames actually presented over the last second.
    PartitionedLabel partitionedLabel(const PerformanceOverlayStatus& status) {
        const auto output = status.partitionedOutputLimitFps.value_or(status.refreshHz.value_or(0));
        if (!output)
            return {status.partitionedRealFps, "≤" + std::to_string(status.multiplier) + "×"};
        const auto real = std::min(status.partitionedRealFps, output);
        const double ratio = std::min<double>(status.multiplier, static_cast<double>(output) / real);
        if (ratio == std::floor(ratio))
            return {real, whole(ratio) + "×"};
        // Round halves up like the editors' toFixed(1), keeping stops next to
        // a whole factor distinguishable from the exact integer.
        const auto tenths = std::round(ratio * 10.0L) / 10.0L;
        return {real, (tenths == std::floor(tenths) ? fixed(ratio, 2) : fixed(tenths, 1)) + "×"};
    }

    /// The profile's Flow Scale, then the one MAKO FG opened with when its
    /// resolution rule lowered it.
    std::string flowLabel(const PerformanceOverlayStatus& status) {
        auto label = whole(status.flowScale * 100.0) + "%";
        if (status.appliedFlowScale)
            label += " > " + whole(*status.appliedFlowScale * 100.0) + "%";
        return label;
    }

    const char* makoFgModeLabel(const ls::MakoFgMode mode) noexcept {
        switch (mode) {
            case ls::MakoFgMode::Quality: return "Quality";
            case ls::MakoFgMode::Balanced: return "Balanced";
            case ls::MakoFgMode::Performance: return "Performance";
            case ls::MakoFgMode::ExtraPerformance: return "Extra Performance";
        }
        return "Balanced";
    }

    const char* scalingMethodLabel(const ls::ScalingMethod method) noexcept {
        switch (method) {
            case ls::ScalingMethod::Native: return "Native Resolution";
            case ls::ScalingMethod::Mako: return "MAKO Scaler";
            case ls::ScalingMethod::Ls1: return "LS1 Quality";
            case ls::ScalingMethod::Ls1Performance: return "LS1 Performance";
        }
        return "MAKO Scaler";
    }

    const char* modelLabel(const ls::FrameGenerationModel model,
            const ls::LsfgModel lsfgModel) noexcept {
        return model == ls::FrameGenerationModel::MakoFg
            ? "MAKO FG" : ls::lsfgModelLabel(lsfgModel);
    }

    // The waiting policy in the policy row's own terms: "Fixed 5×", "Adaptive ≤5×" or "Partitioned 35 · 4×".
    std::string pendingPolicyLabel(const PerformanceOverlayStatus& status) {
        if (status.pendingAdaptive)
            return "Adaptive ≤" + std::to_string(*status.pendingMultiplier) + "×";
        if (status.pendingPartitionedRealFps)
            return "Partitioned " + std::to_string(status.pendingPartitionedRealFps) + " · " +
                std::to_string(*status.pendingMultiplier) + "×";
        return "Fixed " + std::to_string(*status.pendingMultiplier) + "×";
    }

    const char* priorityLabel(const ls::AdaptiveFractionalRealFramePriority priority) noexcept {
        switch (priority) {
            case ls::AdaptiveFractionalRealFramePriority::Low: return "Low";
            case ls::AdaptiveFractionalRealFramePriority::Medium: return "Medium";
            case ls::AdaptiveFractionalRealFramePriority::High: return "High";
            case ls::AdaptiveFractionalRealFramePriority::VeryHigh: return "Very High";
            case ls::AdaptiveFractionalRealFramePriority::Auto: break;
        }
        return "Automatic";
    }

    std::string activityLabel(const OverlayAdaptiveActivity activity, const size_t ceiling) {
        switch (activity) {
            case OverlayAdaptiveActivity::Starting: return "starting";
            case OverlayAdaptiveActivity::WarmingUp: return "warming up";
            case OverlayAdaptiveActivity::Settling: return "settling";
            case OverlayAdaptiveActivity::Recovering: return "recovering";
            case OverlayAdaptiveActivity::Measuring: return "measuring";
            case OverlayAdaptiveActivity::CoolingDown: return "cooling down";
            case OverlayAdaptiveActivity::Testing:
                return "testing " + std::to_string(ceiling) + "×";
            case OverlayAdaptiveActivity::EvenCadence: return "even cadence";
            case OverlayAdaptiveActivity::Active: return "up to " + std::to_string(ceiling) + "×";
            case OverlayAdaptiveActivity::NativeCheck: return "native check";
            case OverlayAdaptiveActivity::Native: return "native";
        }
        return "active";
    }

    std::string capSourceLabel(const OverlayCapSource source, const uint32_t headroomPercent) {
        switch (source) {
            case OverlayCapSource::BaseFpsCap: return "Real FPS Limit";
            case OverlayCapSource::Partitioned: return "Partitioned";
            case OverlayCapSource::Steady: return "Steady";
            case OverlayCapSource::RealFramePriority: return "Real Frame Priority";
            case OverlayCapSource::SmoothCadence: return "Smooth Cadence";
            case OverlayCapSource::ZinkPacing: return "Zink pacing";
            case OverlayCapSource::GpuHeadroom:
                return "GPU Headroom " + std::to_string(headroomPercent) + "%";
            case OverlayCapSource::None: break;
        }
        return {};
    }

    std::string gib(const uint64_t bytes) {
        return fixed(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 1);
    }

    const char* presentModeLabel(const VkPresentModeKHR mode) noexcept {
        switch (mode) {
            case VK_PRESENT_MODE_FIFO_KHR: return "FIFO";
            case VK_PRESENT_MODE_MAILBOX_KHR: return "Mailbox";
            case VK_PRESENT_MODE_IMMEDIATE_KHR: return "Immediate";
            case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO Relaxed";
            default: return "Other";
        }
    }

    const char* encodingLabel(const backend::FrameEncoding encoding) noexcept {
        switch (encoding) {
            case backend::FrameEncoding::Sdr8: return "SDR";
            case backend::FrameEncoding::SdrHighPrecision: return "SDR 10-bit";
            case backend::FrameEncoding::ScRgbLinear: return "HDR scRGB";
            case backend::FrameEncoding::Hdr10Pq:
            case backend::FrameEncoding::Hdr10PqPacked: return "HDR10";
        }
        return "SDR";
    }

    /// Diagnostic reason names use hyphens; the overlay shows words.
    std::string words(std::string_view reason) {
        std::string result(reason);
        std::replace(result.begin(), result.end(), '-', ' ');
        return result;
    }

    // Why scaling is inactive, in words. In Gaming Mode the Renderer refuses scaling for the whole
    // game (`process-unsupported`) while HDR may pass through Gamescope's WSI layer. MAKO's
    // launchers turn that layer off, so through them only Gamescope WSI Compatibility with HDR gets
    // here; without them, Steam's own WSI does. Both fixes need a game restart.
    std::string scalingInactiveLabel(std::string_view reason, const bool makoLaunch) {
        if (reason == "process-unsupported")
            return makoLaunch ? "turn off WSI or HDR" : "use MAKO's launch option";
        return words(reason);
    }

    std::string extentLabel(const VkExtent2D extent) {
        return std::to_string(extent.width) + "×" + std::to_string(extent.height);
    }

    char32_t decode(std::string_view text, size_t& position) noexcept {
        const auto byte = static_cast<unsigned char>(text[position++]);
        if (byte < 0x80)
            return byte;
        size_t extra = 0;
        char32_t value = 0;
        if ((byte & 0xE0) == 0xC0) { extra = 1; value = byte & 0x1F; }
        else if ((byte & 0xF0) == 0xE0) { extra = 2; value = byte & 0x0F; }
        else if ((byte & 0xF8) == 0xF0) { extra = 3; value = byte & 0x07; }
        else return U'?';
        for (size_t index = 0; index < extra; ++index) {
            if (position >= text.size() ||
                    (static_cast<unsigned char>(text[position]) & 0xC0) != 0x80)
                return U'?';
            value = (value << 6) | (static_cast<unsigned char>(text[position++]) & 0x3F);
        }
        return value;
    }

    /// Byte length of the first `cells` code points.
    size_t utf8Prefix(std::string_view text, const size_t cells) noexcept {
        size_t position = 0;
        for (size_t count = 0; count < cells && position < text.size(); ++count)
            decode(text, position);
        return position;
    }

    size_t glyphIndex(const char32_t codepoint) noexcept {
        if (codepoint >= 0x20 && codepoint < 0x7F)
            return codepoint - 0x20;
        for (size_t index = 0x7F - 0x20; index < overlay_font::codepoints.size(); ++index)
            if (overlay_font::codepoints[index] == codepoint)
                return index;
        return '?' - 0x20;
    }

    uint64_t nanoseconds(const Clock::time_point time) noexcept {
        return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            time.time_since_epoch()).count());
    }

    constexpr uint64_t frameMask = ~uint64_t{1};

    double srgbToLinear(const double value) noexcept {
        return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    }

    double pq(const double nits) noexcept {
        constexpr double m1 = 0.1593017578125;
        constexpr double m2 = 78.84375;
        constexpr double c1 = 0.8359375;
        constexpr double c2 = 18.8515625;
        constexpr double c3 = 18.6875;
        const double y = std::pow(std::clamp(nits / 10000.0, 0.0, 1.0), m1);
        return std::pow((c1 + c2 * y) / (1.0 + c3 * y), m2);
    }

    uint16_t half(const float value) noexcept {
        uint32_t bits{};
        std::memcpy(&bits, &value, sizeof(bits));
        const uint32_t sign = (bits >> 16) & 0x8000;
        const int32_t exponent = static_cast<int32_t>((bits >> 23) & 0xFF) - 127 + 15;
        const uint32_t mantissa = bits & 0x7FFFFF;
        if (exponent <= 0)
            return static_cast<uint16_t>(sign);
        if (exponent >= 31)
            return static_cast<uint16_t>(sign | 0x7BFF);
        // Round to nearest; a carry correctly advances the exponent.
        return static_cast<uint16_t>(sign | ((static_cast<uint32_t>(exponent) << 10) +
            ((mantissa + 0x1000) >> 13)));
    }

    uint32_t unorm10(const double value) noexcept {
        return static_cast<uint32_t>(std::lround(std::clamp(value, 0.0, 1.0) * 1023.0));
    }

}

    size_t utf8Length(std::string_view text) noexcept {
        size_t count = 0;
        for (size_t position = 0; position < text.size(); ++count)
            decode(text, position);
        return count;
    }

    namespace {
        // Limit a chain's share of the row while preserving its execution order and omitted count.
        std::string barShaderNames(const std::vector<std::string>& labels) {
            constexpr size_t budget = 24;
            std::string shown;
            size_t used = 0;
            for (size_t i = 0; i < labels.size(); ++i) {
                const auto more = labels.size() - i - 1;
                const auto suffix = more ? " +" + std::to_string(more) : std::string{};
                const size_t separator = i ? 2 : 0;
                const auto length = utf8Length(labels[i]);
                if (used + separator + length + suffix.size() > budget) {
                    if (i)
                        return shown + " +" + std::to_string(more + 1);
                    const auto prefix = utf8Prefix(labels[i], budget - suffix.size() - 1);
                    return labels[i].substr(0, prefix) + "…" + suffix;
                }
                if (i)
                    shown += ", ";
                shown += labels[i];
                used += separator + length;
            }
            return shown;
        }
    }

    std::vector<Line> overlayLines(const PerformanceOverlayStatus& status,
            const Metrics& metrics, const ls::OverlayStyle style) {
        if (style == ls::OverlayStyle::FpsOnly)
            return {{Line::Kind::Text, whole(metrics.outputFps), {}, Tone::Value}};

        std::vector<Line> lines;
        if (style == ls::OverlayStyle::Bar) {
            // Keep numeric fields steady as readings cross 9 or 99.
            const auto number = [](const double value, const int precision = 0) {
                auto digits = precision ? fixed(value, precision) : whole(value);
                const size_t width = precision ? 4 : 3;
                if (digits.size() < width)
                    digits.insert(0, width - digits.size(), ' ');
                return digits;
            };
            // Append in rectangle reading order. Priority controls which fields survive a tight fit.
            using enum BarPriority;
            auto group = BarGroup::Frames;
            const auto field = [&](const BarPriority priority, std::string label, std::vector<TextRun> runs,
                    const Tone tone = Tone::Label, std::string compact = {}) {
                lines.push_back({Line::Kind::Text, std::move(label), std::move(runs), tone, std::move(compact),
                    group, priority});
            };
            field(Core, "FPS", {{number(metrics.outputFps), Tone::Value}}, Tone::Real);
            if (metrics.generatedFps >= 0.5)
                field(Primary, "", {{number(metrics.realFps) + " real", Tone::Real}, {" + ", Tone::Muted},
                    {number(metrics.generatedFps) + " gen", Tone::Output}});
            lines.push_back(Line{Line::Kind::Graph, {}, {}});

            group = BarGroup::Timing;
            if (metrics.realFrameMs)
                field(Primary, "Frame", {{number(*metrics.realFrameMs, 1) + " ms", Tone::Real}});
            if (metrics.generatedFps >= 0.5 && metrics.outputFrameMs)
                field(Detail, "Out", {{number(*metrics.outputFrameMs, 1) + " ms", Tone::Output}});
            if (metrics.realMaxMs) {
                const bool hitch = metrics.realFrameMs && *metrics.realMaxMs > 2 * *metrics.realFrameMs;
                field(Detail, "3s max", {{number(*metrics.realMaxMs, 1) + " ms", hitch ? Tone::Warning : Tone::Real}});
            }

            group = BarGroup::Generation;
            const bool fgEnabled = status.frameGenerationProvisioned && status.frameGenerationEnabled &&
                !status.frameGenerationUnavailable;
            const bool delivering = fgEnabled && status.frameGenerationActive && !status.frameGenerationPaused;
            if (status.frameGenerationProvisioned && status.frameGenerationUnavailable) {
                field(Core, "FG", {{"unavailable", Tone::Warning}});
            } else if (!fgEnabled) {
                field(Core, "FG", {{"off", Tone::Muted}});
            } else if (delivering && !status.adaptive && status.partitionedRealFps) {
                const auto split = partitionedLabel(status);
                field(Core, modelLabel(status.model, status.lsfgModel), {{split.policy(), Tone::Value}},
                    Tone::Label, "FG " + split.factor);
            } else {
                std::string policy = status.adaptive
                    ? (status.adaptiveSteady ? "Steady" : "Fractional")
                    : std::to_string(status.multiplier) + "×";
                if (status.frameGenerationPaused)
                    policy = "paused";
                else if (!status.frameGenerationActive)
                    policy = "starting";
                const auto detail = status.adaptive && delivering ? "Adaptive " + policy : policy;
                field(Core, modelLabel(status.model, status.lsfgModel), {{detail, status.frameGenerationPaused ? Tone::Warning : Tone::Value}},
                    Tone::Label, status.adaptive && delivering ? policy : "FG " + policy);
            }
            if (status.frameGenerationProvisioned && status.pendingMultiplier)
                field(Primary, "Pending", {{(status.pendingAdaptive ? "≤" : "") +
                    std::to_string(*status.pendingMultiplier) + "× after restart", Tone::Warning}});
            if (fgEnabled && status.adaptive && status.targetFps)
                field(Primary, "Target", {{std::to_string(status.targetFps) + " FPS", Tone::Value}});
            if (fgEnabled)
                field(Primary, "Flow", {{flowLabel(status), Tone::Value}});
            if (delivering && metrics.realFps >= 0.5)
                field(Detail, "Delivery", {{fixed(metrics.outputFps / metrics.realFps, 1) + "×", Tone::Output}});
            if (delivering && metrics.skippedFps >= 0.5)
                field(Primary, "Skipped", {{whole(metrics.skippedFps) + "/s", Tone::Warning}});
            if (delivering && status.adaptive && status.adaptiveActivity)
                field(Detail, "State", {{activityLabel(*status.adaptiveActivity, status.adaptiveCeiling), Tone::Value}});

            group = BarGroup::Effects;
            if (status.scalingActive)
                field(Primary, "Scale", {{fixed(status.scalingFactor, 2) + "×", Tone::Value}});
            if (metrics.shadersLoaded && !metrics.shaderLabels.empty()) {
                const auto& first = metrics.shaderLabels.front();
                const auto compact = metrics.shaderLabels.size() == 1 && utf8Length(first) <= 7 ?
                    "FX " + first : "FX " + std::to_string(metrics.shaderLabels.size()) + " on";
                field(Core, "Shaders", {{barShaderNames(metrics.shaderLabels), Tone::Value}}, Tone::Label, compact);
            } else {
                const bool missing = metrics.shadersRequested && !metrics.shadersLoaded;
                const std::string state = metrics.shadersLoaded ? "on" : missing ? "unloaded" : "off";
                field(Core, "Shaders", {{state, missing ? Tone::Warning : Tone::Muted}}, Tone::Label, "FX " + state);
            }

            group = BarGroup::Gpu;
            if (metrics.gpuBusyPercent) {
                const auto percent = static_cast<double>(*metrics.gpuBusyPercent);
                field(Primary, "GPU", {{number(percent) + "%", readingTone(percent, 85, 97, Tone::Gpu)}}, Tone::Gpu);
            }
            if (metrics.gpuFrequencyHz)
                field(Detail, "GPU clock", {{whole(static_cast<double>(*metrics.gpuFrequencyHz) / 1e6) + " MHz", Tone::Gpu}}, Tone::Gpu);
            if (metrics.gpuTemperatureMc) {
                const double celsius = std::round(static_cast<double>(*metrics.gpuTemperatureMc) / 1000.0);
                field(Detail, "GPU temp", {{number(celsius) + "°C", readingTone(celsius, 80, 90, Tone::Gpu)}}, Tone::Gpu);
            }
            if (metrics.gpuPowerUw)
                field(Detail, "GPU power", {{number(static_cast<double>(*metrics.gpuPowerUw) / 1e6) + " W", Tone::Gpu}}, Tone::Gpu);

            group = BarGroup::Memory;
            if (metrics.vramUsedBytes)
                field(Primary, "VRAM", {{gib(*metrics.vramUsedBytes) + " GiB", Tone::Memory}}, Tone::Memory);

            group = BarGroup::Cpu;
            if (metrics.cpuPercent) {
                const double percent = std::round(*metrics.cpuPercent);
                field(Primary, "CPU", {{number(percent) + "%", readingTone(percent, 80, 95, Tone::Cpu)}}, Tone::Cpu);
            }
            if (metrics.busiestCorePercent) {
                const double load = std::round(*metrics.busiestCorePercent);
                field(Detail, "Busiest core", {{number(load) + "%", readingTone(load, 80, 95, Tone::Cpu)}}, Tone::Cpu);
            }

            group = BarGroup::Display;
            if (status.refreshHz)
                field(Detail, "Display", {{std::to_string(*status.refreshHz) + " Hz", Tone::Value}});
            return lines;
        }
        const auto text = [&](std::string label, std::vector<TextRun> runs, const Tone tone = Tone::Label) {
            lines.push_back({Line::Kind::Text, std::move(label), std::move(runs), tone});
        };
        // Readings the system or driver does not provide keep their rectangle row.
        static constexpr const char* unavailable = "Unavailable";
        lines.push_back(Line{Line::Kind::Header, "MAKO", {{status.profileName, Tone::Muted}}});

        const bool generating = metrics.generatedFps >= 0.5;
        std::vector<TextRun> fps{{whole(metrics.outputFps), Tone::Value}};
        if (generating) {
            fps.push_back({"  " + whole(metrics.realFps) + " real", Tone::Real});
            fps.push_back({" + ", Tone::Muted});
            fps.push_back({whole(metrics.generatedFps) + " generated", Tone::Output});
        } else {
            fps.push_back({"  real frames only", Tone::Muted});
        }
        text("FPS", std::move(fps), Tone::Real);
        lines.push_back(Line{Line::Kind::Graph, {}, {}});

        std::vector<TextRun> frame;
        if (metrics.realFrameMs) {
            frame.push_back({fixed(*metrics.realFrameMs, 1) + " ms real", Tone::Real});
            if (generating && metrics.outputFrameMs) {
                frame.push_back({" · ", Tone::Muted});
                frame.push_back({fixed(*metrics.outputFrameMs, 1) + " out", Tone::Output});
            }
            if (metrics.realMaxMs) {
                const bool hitch = *metrics.realMaxMs > *metrics.realFrameMs * 2.0;
                frame.push_back({" · max " + fixed(*metrics.realMaxMs, 1),
                    hitch ? Tone::Warning : Tone::Muted});
            }
        } else {
            frame.push_back({"waiting for frames", Tone::Muted});
        }
        text("Timing", std::move(frame), Tone::Real);

        const auto note = [&](std::string message, const Tone tone) {
            text("Note", {{std::move(message), tone}});
        };
        // Anti-Lag acts on the game's own frame queue, so it is shown even
        // without Frame Generation.
        const auto antiLagLine = [&] {
            if (status.antiLag)
                text("", {{std::string(*status.antiLag), Tone::Muted}});
        };
        if (!status.frameGenerationProvisioned) {
            text("Frame Gen", {{"Off (not loaded at launch)", Tone::Muted}});
            antiLagLine();
        } else if (status.frameGenerationUnavailable) {
            text("Frame Gen", {{"Unavailable · " + words(*status.frameGenerationUnavailable),
                Tone::Warning}});
            antiLagLine();
        } else if (!status.frameGenerationEnabled) {
            text("Frame Gen", {{"Off", Tone::Muted}});
            antiLagLine();
        } else {
            std::vector<TextRun> model;
            if (status.model == ls::FrameGenerationModel::MakoFg)
                model.push_back({std::string("MAKO FG · ") + makoFgModeLabel(status.makoFgMode),
                    Tone::Value});
            else
                model.push_back({std::string(ls::lsfgModelLabel(status.lsfgModel)) +
                    (status.lighterModel ? " · Performance model" : ""), Tone::Value});
            if (status.ultraPerformance)
                model.push_back({" · Ultra", Tone::Muted});
            if (status.frameGenerationPaused)
                model.push_back({" · paused", Tone::Warning});
            else if (!status.frameGenerationActive)
                model.push_back({" · starting", Tone::Muted});
            text("Frame Gen", std::move(model));

            std::vector<TextRun> policy;
            if (status.adaptive)
                policy.push_back({std::string(status.adaptiveSteady ? "Steady" : "Fractional") + " > " +
                    std::to_string(status.targetFps) + " · ≤" +
                    std::to_string(status.adaptiveMaxMultiplier) + "×", Tone::Value});
            else if (status.partitionedRealFps)
                policy.push_back({partitionedLabel(status).policy(), Tone::Value});
            else
                policy.push_back({"Fixed " + std::to_string(status.multiplier) + "×", Tone::Value});
            std::string options;
            const auto option = [&](const std::string& value) {
                options += (options.empty() ? "" : " · ") + value;
            };
            if (!status.adaptive && status.partitionedRealFps && status.partitionedOutputLimitFps)
                option(std::to_string(*status.partitionedOutputLimitFps) + " FPS limit");
            const auto flow = "Flow " + flowLabel(status);
            if (!status.adaptive && status.partitionedRealFps &&
                    utf8Length(policy.front().text) + utf8Length(" · ") + utf8Length(flow) > columns - labelColumns)
                option(flow);
            else
                policy.push_back({" · " + flow, Tone::Muted});
            text("", std::move(policy));

            if (status.adaptive && status.smoothCadence)
                option("Smooth Cadence");
            if (status.adaptive && !status.adaptiveSteady &&
                    status.realFramePriority != ls::AdaptiveFractionalRealFramePriority::Auto)
                option(std::string("Priority ") + priorityLabel(status.realFramePriority));
            if (status.adaptive && status.targetFollowsRefresh)
                option("Refresh target");
            if (status.cadenceRecovery)
                option("Cadence Recovery");
            // Anti-Lag takes its own row rather than lose its qualifier to the ellipsis.
            const bool antiLagRow = status.antiLag && !options.empty() &&
                utf8Length(options) + utf8Length(" · ") + utf8Length(*status.antiLag) >
                    columns - labelColumns;
            if (status.antiLag && !antiLagRow)
                option(std::string(*status.antiLag));
            if (!options.empty())
                text("", {{std::move(options), Tone::Muted}});
            if (antiLagRow)
                antiLagLine();

            if (!status.frameGenerationPaused) {
                std::vector<TextRun> delivery;
                delivery.push_back({metrics.realFps >= 0.5
                    ? fixed(metrics.outputFps / metrics.realFps, 1) + "× now" : "no frames yet", Tone::Value});
                if (metrics.skippedFps >= 0.5)
                    delivery.push_back({" · " + whole(metrics.skippedFps) + " skipped", Tone::Warning});
                if (status.adaptive && status.adaptiveActivity)
                    delivery.push_back({" · " + activityLabel(*status.adaptiveActivity, status.adaptiveCeiling),
                        Tone::Muted});
                text("Delivery", std::move(delivery));
            }
        }
        if (status.modelFallbackFrom)
            note(std::string(modelLabel(*status.modelFallbackFrom, status.lsfgModel)) +
                " unavailable > " + modelLabel(status.model, status.lsfgModel), Tone::Warning);
        if (status.modelPending)
            note(std::string(modelLabel(*status.modelPending, status.pendingLsfgModel)) +
                " starts after a game restart", Tone::Muted);
        else if (status.restartPending)
            note("Some changes need a game restart", Tone::Muted);
        // A multiplier the game's swapchain has no room for starts when the game recreates it, which most games
        // do only at a restart.
        if (status.frameGenerationProvisioned && status.pendingMultiplier)
            note(pendingPolicyLabel(status) + " starts after a game restart", Tone::Warning);
        else if (status.recreationPending)
            note("Changes wait for a resolution change", Tone::Muted);

        // The cap handed to the real-frame pacer for the latest game frame,
        // named by its owner unless the Frame Gen line already names it, as
        // Partitioned and Steady do; GPU Headroom gets its own row when it is
        // set but another owner holds the lower cap.
        if (status.liveCapFps > 0.0) {
            const bool integral = std::abs(status.liveCapFps - std::round(status.liveCapFps)) < 0.05;
            const bool namedAbove = !status.adaptive
                ? status.partitionedRealFps && status.liveCapSource == OverlayCapSource::Partitioned
                : status.adaptiveSteady && status.liveCapSource == OverlayCapSource::Steady;
            std::vector<TextRun> cap{{fixed(status.liveCapFps, integral ? 0 : 1) + " FPS", Tone::Value}};
            if (!namedAbove)
                cap.push_back({" · " + capSourceLabel(status.liveCapSource, status.gpuHeadroomPercent),
                    status.liveCapSource == OverlayCapSource::GpuHeadroom ? Tone::Warning : Tone::Muted});
            text("Real cap", std::move(cap));
        }
        if (status.gpuHeadroomPercent > 0 && status.liveCapSource != OverlayCapSource::GpuHeadroom)
            text("Headroom", {{std::to_string(status.gpuHeadroomPercent) + "%", Tone::Value},
                {" · not limiting", Tone::Muted}});

        if (!status.scalingEnabled) {
            text("Scaling", {{"Off", Tone::Muted}});
        } else if (!status.scalingActive) {
            std::string inactive = "Inactive";
            if (status.scalingInactiveReason)
                inactive += " · " + scalingInactiveLabel(*status.scalingInactiveReason, status.makoLaunch);
            text("Scaling", {{std::move(inactive), Tone::Muted}});
        } else {
            text("Scaling", {{std::string(scalingMethodLabel(status.scalingMethod)) + " " +
                fixed(status.scalingFactor, 2) + "×" + (status.scalingAntiAliasing ? " · SMAA" : ""),
                Tone::Value}});
            text("", {{extentLabel(status.sourceExtent) + " > " + extentLabel(status.outputExtent),
                Tone::Muted}});
            if (status.scalingRequestedFactor)
                text("", {{"Limited from " + fixed(*status.scalingRequestedFactor, 2) + "× by " +
                    (status.scalingLimitedByMemory ? "memory" : "display"), Tone::Muted}});
            if (status.scalingFallbackFrom) {
                // The running scaler is named on the row above.
                std::string fallback = std::string(scalingMethodLabel(*status.scalingFallbackFrom)) +
                    " failed";
                if (!status.scalingFallbackReason.empty())
                    fallback += " · " + words(status.scalingFallbackReason);
                text("", {{std::move(fallback), Tone::Warning}});
            }
            // A MAKO Scaler fallback is already named above. HDR output is a
            // documented limit; any other reason is a failure.
            const auto& antiAliasingReason = status.scalingAntiAliasingInactiveReason;
            if (!antiAliasingReason.empty() && antiAliasingReason != "scaler-unavailable" &&
                    antiAliasingReason != "method") {
                const bool expected = antiAliasingReason == "hdr-output";
                text("", {{"SMAA off · " + words(antiAliasingReason),
                    expected ? Tone::Muted : Tone::Warning}});
            }
        }

        if (!metrics.shadersRequested && !metrics.shadersLoaded) {
            text("Shaders", {{"Off", Tone::Muted}});
        } else if (!metrics.shadersLoaded) {
            text("Shaders", {{"Requested, layer not loaded", Tone::Warning}});
        } else if (metrics.shaderLabels.empty()) {
            text("Shaders", {{"On", Tone::Value}});
        } else {
            std::string joined;
            for (const auto& label : metrics.shaderLabels)
                joined += (joined.empty() ? "" : " · ") + label;
            text("Shaders", {{std::move(joined), Tone::Value}});
        }

        std::vector<TextRun> gpu;
        const auto separator = [](std::vector<TextRun>& runs) {
            if (!runs.empty())
                runs.push_back({" · ", Tone::Muted});
        };
        if (metrics.gpuBusyPercent)
            gpu.push_back({std::to_string(*metrics.gpuBusyPercent) + "%",
                readingTone(static_cast<double>(*metrics.gpuBusyPercent), 85, 97, Tone::Gpu)});
        if (metrics.gpuFrequencyHz) {
            separator(gpu);
            gpu.push_back({whole(static_cast<double>(*metrics.gpuFrequencyHz) / 1e6) + " MHz", Tone::Value});
        }
        if (metrics.gpuTemperatureMc) {
            separator(gpu);
            const double celsius = std::round(static_cast<double>(*metrics.gpuTemperatureMc) / 1000.0);
            gpu.push_back({fixed(celsius, 0) + "°C", readingTone(celsius, 80, 90, Tone::Gpu)});
        }
        if (metrics.gpuPowerUw) {
            separator(gpu);
            gpu.push_back({fixed(static_cast<double>(*metrics.gpuPowerUw) / 1e6, 1) + " W", Tone::Value});
        }
        if (gpu.empty())
            gpu.push_back({unavailable, Tone::Muted});
        text("GPU", std::move(gpu), Tone::Gpu);

        // Integrated GPUs keep most game memory in GTT, so show both pools.
        std::vector<TextRun> memory;
        if (metrics.vramUsedBytes && metrics.vramTotalBytes && *metrics.vramTotalBytes > 0)
            memory.push_back({"VRAM " + gib(*metrics.vramUsedBytes) + "/" + gib(*metrics.vramTotalBytes),
                Tone::Memory});
        if (metrics.gttUsedBytes && metrics.gttTotalBytes && *metrics.gttTotalBytes > 0) {
            separator(memory);
            memory.push_back({"GTT " + gib(*metrics.gttUsedBytes) + "/" + gib(*metrics.gttTotalBytes),
                Tone::Memory});
        }
        if (!memory.empty())
            memory.push_back({" GiB", Tone::Value});
        else
            memory.push_back({unavailable, Tone::Muted});
        text("Memory", std::move(memory), Tone::Memory);

        // A game limited by one thread can saturate one core at a low average.
        if (metrics.cpuPercent) {
            const auto cpuLoad = [](const double percent) -> TextRun {
                const double rounded = std::round(percent);
                return {fixed(rounded, 0) + "%", readingTone(rounded, 80, 95, Tone::Cpu)};
            };
            std::vector<TextRun> cpu;
            cpu.reserve(metrics.busiestCorePercent ? 3 : 1);
            cpu.push_back(cpuLoad(*metrics.cpuPercent));
            if (metrics.busiestCorePercent) {
                cpu.push_back({" · busiest core ", Tone::Muted});
                cpu.push_back(cpuLoad(*metrics.busiestCorePercent));
            }
            text("CPU", std::move(cpu), Tone::Cpu);
        } else {
            text("CPU", {{metrics.cpuMeasuring ? "Measuring" : unavailable, Tone::Muted}}, Tone::Cpu);
        }

        std::vector<TextRun> display;
        display.push_back({status.refreshHz ? std::to_string(*status.refreshHz) + " Hz"
            : status.gamescope ? "Gamescope" : "Desktop", Tone::Value});
        if (status.variableRefresh)
            display.push_back({" · VRR", Tone::Value});
        display.push_back({std::string(" · ") + presentModeLabel(status.presentMode), Tone::Muted});
        display.push_back({std::string(" · ") + encodingLabel(status.encoding), Tone::Muted});
        text("Display", std::move(display));
        return lines;
    }

    uint64_t skippedEvent(const uint64_t time, const size_t count) noexcept {
        return (time & ~uint64_t{0xFF}) | std::min<size_t>(count, 0xFF);
    }

    FrameWindow frameWindow(const std::span<const uint64_t> realFrames,
            const std::span<const uint64_t> outputFrames, const std::span<const uint64_t> skippedFrames,
            const uint64_t now, const uint64_t window) {
        FrameWindow result;
        const uint64_t start = now > window ? now - window : 0;
        // A history younger than the window (just enabled) covers only the
        // time since its first frame; dividing by the whole window would
        // under-report the rate for that first second.
        const auto coveredSeconds = [&](const std::span<const uint64_t> frames) {
            uint64_t covered = window;
            if (!frames.empty()) {
                const uint64_t oldest = frames.front() & frameMask;
                if (oldest > start && oldest < now)
                    covered = now - oldest;
            }
            return static_cast<double>(std::max<uint64_t>(covered, 1)) / 1e9;
        };
        const auto summarize = [&](const std::span<const uint64_t> frames, const double seconds,
                double& rate, std::optional<double>& averageMs, std::optional<double>* maximumMs,
                double* generatedRate) {
            size_t count = 0;
            size_t generated = 0;
            uint64_t first = 0;
            uint64_t last = 0;
            uint64_t previous = 0;
            uint64_t longest = 0;
            for (const auto entry : frames) {
                const uint64_t time = entry & frameMask;
                if (time > now)
                    continue;
                if (time > start) {
                    if (count == 0)
                        first = time;
                    else if (time > last)
                        longest = std::max(longest, time - last);
                    if (count == 0 && previous != 0 && time > previous)
                        longest = std::max(longest, time - previous);
                    last = time;
                    ++count;
                    generated += entry & 1;
                }
                previous = time;
            }
            rate = static_cast<double>(count) / seconds;
            if (generatedRate)
                *generatedRate = static_cast<double>(generated) / seconds;
            if (count >= 2 && last > first)
                averageMs = static_cast<double>(last - first) / 1e6 / static_cast<double>(count - 1);
            if (maximumMs && longest > 0)
                *maximumMs = static_cast<double>(longest) / 1e6;
        };
        summarize(realFrames, coveredSeconds(realFrames), result.realFps, result.realFrameMs,
            &result.realMaxMs, nullptr);
        const double outputSeconds = coveredSeconds(outputFrames);
        std::optional<double> unusedMaximum;
        summarize(outputFrames, outputSeconds, result.outputFps, result.outputFrameMs, &unusedMaximum,
            &result.generatedFps);
        // Skipped events are sparse; rate them over the output stream's span.
        size_t skipped = 0;
        for (const auto entry : skippedFrames) {
            const uint64_t time = entry & ~uint64_t{0xFF};
            if (time > start && time <= now)
                skipped += entry & 0xFF;
        }
        result.skippedFps = static_cast<double>(skipped) / outputSeconds;
        return result;
    }

    std::vector<float> frameGraph(const std::span<const uint64_t> frames, const uint64_t now,
            const uint64_t window, const size_t width) {
        std::vector<float> columns(width, 0.0F);
        if (width == 0 || window == 0)
            return columns;
        const uint64_t start = now > window ? now - window : 0;
        const auto column = [&](const uint64_t time) -> size_t {
            if (time <= start)
                return 0;
            const auto offset = static_cast<double>(time - start) / static_cast<double>(window);
            return std::min(width - 1, static_cast<size_t>(offset * static_cast<double>(width)));
        };
        uint64_t previous = 0;
        for (const auto entry : frames) {
            const uint64_t time = entry & frameMask;
            if (previous != 0 && time > previous && time > start && time <= now) {
                const auto duration = static_cast<float>(static_cast<double>(time - previous) / 1e6);
                for (size_t index = column(previous); index <= column(time); ++index)
                    columns[index] = std::max(columns[index], duration);
            }
            previous = time;
        }
        return columns;
    }

    size_t faceForExtent(const VkExtent2D extent, const ls::OverlaySize size) noexcept {
        // Large: 14 px text at 800 lines matches the Steam Deck's Decky panel,
        // stepping through the 14, 19, 24 and 32 px faces as the height grows.
        constexpr uint32_t largeMinimum = 14;
        const double target = largeMinimum * static_cast<double>(extent.height) / 800.0;
        size_t large = 0;
        for (size_t index = 0; index < overlay_font::faces.size(); ++index) {
            const auto pixels = overlay_font::faces[index].pixelSize;
            if (pixels == largeMinimum || (pixels > largeMinimum && pixels <= target + 0.5))
                large = index;
        }
        if (size == ls::OverlaySize::Large)
            return large;
        // Medium and Small take the face nearest 75% and 50% of Large,
        // preferring the smaller face on a tie.
        const double wanted = overlay_font::faces[large].pixelSize *
            (size == ls::OverlaySize::Medium ? 0.75 : 0.5);
        size_t selected = 0;
        for (size_t index = 1; index < overlay_font::faces.size(); ++index)
            if (std::abs(overlay_font::faces[index].pixelSize - wanted) <
                    std::abs(overlay_font::faces[selected].pixelSize - wanted))
                selected = index;
        return selected;
    }

    namespace {
        struct FaceMetrics {
            uint32_t advance;
            uint32_t line;
            uint32_t padding;
            uint32_t gap;
        };

        FaceMetrics faceMetrics(const size_t face) noexcept {
            const auto& font = overlay_font::faces[std::min(face, overlay_font::faces.size() - 1)];
            return {
                .advance = font.advance,
                .line = font.lineHeight,
                .padding = font.advance * 3U / 2U,
                .gap = std::max(2U, font.lineHeight / 3U),
            };
        }

        uint32_t lineHeight(const Line& line, const FaceMetrics& metrics) noexcept {
            switch (line.kind) {
                case Line::Kind::Header: return metrics.line + metrics.gap;
                case Line::Kind::Graph:
                    return static_cast<uint32_t>(graphRows) * metrics.line + metrics.gap;
                case Line::Kind::Text: return metrics.line;
            }
            return metrics.line;
        }
    }

    PanelGeometry panelGeometry(const size_t face, const std::span<const Line> lines,
            const ls::OverlayStyle style, const uint32_t availableWidth) {
        const auto metrics = faceMetrics(face);
        PanelGeometry geometry;
        geometry.style = style;
        if (style == ls::OverlayStyle::FpsOnly) {
            // Reserve three digits so the panel stays steady across 9/10 and 99/100 FPS.
            const size_t digits = lines.empty() ? 0 : lines.front().label.size();
            geometry.padding = std::max(2U, metrics.line / 4);
            geometry.width = (static_cast<uint32_t>(std::max<size_t>(3, digits)) + 2) * metrics.advance;
            geometry.height = metrics.line + 2 * geometry.padding;
            return geometry;
        }
        if (style == ls::OverlayStyle::Bar) {
            geometry.padding = std::max(2U, metrics.line / 4);
            geometry.width = availableWidth;
            geometry.height = metrics.line + 2 * geometry.padding;
            const bool narrow = availableWidth / metrics.advance < 56;
            // Leave room inside both ends even on TVs. Reclaim some padding for very narrow windows.
            const uint32_t inset = std::min(availableWidth / 16, std::max(3 * metrics.advance, availableWidth / 50));
            uint32_t remaining = availableWidth - 2 * inset;
            const uint32_t graphWidth = std::min(14 * metrics.advance, availableWidth / 8);
            const auto textWidth = [&](const Line& field) {
                size_t cells = field.label.empty() ? 0 : utf8Length(field.label) + 1;
                for (const auto& run : field.runs)
                    cells += utf8Length(run.text);
                return cells * metrics.advance;
            };
            std::array<bool, static_cast<size_t>(BarGroup::Count)> fittedGroups{};
            uint32_t groupCount = 0;
            geometry.barFields.reserve(lines.size());
            for (const auto priority : {BarPriority::Core, BarPriority::Primary, BarPriority::Detail}) {
                for (size_t index = 0; index < lines.size(); ++index) {
                    const auto& field = lines[index];
                    if (field.barPriority != priority)
                        continue;
                    size_t width = graphWidth;
                    auto& groupFitted = fittedGroups[static_cast<size_t>(field.barGroup)];
                    uint32_t spacing = 0;
                    if (!geometry.barFields.empty())
                        spacing = groupFitted ? metrics.advance : 2 * metrics.advance;
                    bool compact = false;
                    if (field.kind != Line::Kind::Graph) {
                        width = textWidth(field);
                        if (!field.compactText.empty() && (narrow || spacing + width > remaining)) {
                            compact = true;
                            width = utf8Length(field.compactText) * metrics.advance;
                        }
                    }
                    if (width < 3 || spacing + width > remaining)
                        continue;
                    geometry.barFields.push_back({index, 0, static_cast<uint32_t>(width), compact});
                    remaining -= spacing + static_cast<uint32_t>(width);
                    if (!groupFitted) {
                        groupFitted = true;
                        ++groupCount;
                    }
                    if (field.kind == Line::Kind::Graph)
                        geometry.graphWidth = graphWidth;
                }
            }
            // Spend spare cells on full shader and policy labels before widening gaps.
            for (auto& placed : geometry.barFields) {
                if (!placed.compact)
                    continue;
                const auto full = textWidth(lines[placed.line]);
                if (full <= remaining + placed.width) {
                    remaining = remaining + placed.width - static_cast<uint32_t>(full);
                    placed.width = static_cast<uint32_t>(full);
                    placed.compact = false;
                }
            }
            std::ranges::sort(geometry.barFields, {}, &PanelGeometry::BarField::line);
            // Keep related readings one cell apart. Share spare width only between distinct groups.
            uint32_t x = inset;
            for (size_t i = 0; i < geometry.barFields.size(); ++i) {
                auto& placed = geometry.barFields[i];
                if (i > 0) {
                    x += metrics.advance;
                    if (lines[geometry.barFields[i - 1].line].barGroup != lines[placed.line].barGroup) {
                        --groupCount;
                        const auto extra = remaining / groupCount;
                        remaining -= extra;
                        x += metrics.advance + extra;
                    }
                }
                placed.x = x;
                x += placed.width;
            }
            return geometry;
        }
        geometry.padding = metrics.padding;
        geometry.graphWidth = columns * metrics.advance;
        geometry.width = geometry.graphWidth + 2 * metrics.padding;
        geometry.height = 2 * metrics.padding;
        for (const auto& line : lines)
            geometry.height += lineHeight(line, metrics);
        return geometry;
    }

    Placement panelPlacement(const ls::OverlayPosition position, const VkExtent2D image,
            const VkExtent2D panel) noexcept {
        const VkExtent2D visible{std::min(image.width, panel.width), std::min(image.height, panel.height)};
        const uint32_t right = image.width - visible.width;
        const uint32_t bottom = image.height - visible.height;
        uint32_t x = 0;
        uint32_t y = 0;
        switch (position) {
            case ls::OverlayPosition::TopLeft: break;
            case ls::OverlayPosition::TopCenter: x = right / 2; break;
            case ls::OverlayPosition::TopRight: x = right; break;
            case ls::OverlayPosition::Center: x = right / 2; y = bottom / 2; break;
            case ls::OverlayPosition::BottomLeft: y = bottom; break;
            case ls::OverlayPosition::BottomCenter: x = right / 2; y = bottom; break;
            case ls::OverlayPosition::BottomRight: x = right; y = bottom; break;
        }
        return {.offset = {static_cast<int32_t>(x), static_cast<int32_t>(y)}, .extent = visible};
    }

    Placement barPlacement(const ls::OverlayBarPosition edge, const VkExtent2D image,
            const VkExtent2D bar) noexcept {
        const auto position = edge == ls::OverlayBarPosition::Bottom
            ? ls::OverlayPosition::BottomCenter : ls::OverlayPosition::TopCenter;
        return panelPlacement(position, image, bar);
    }

    std::optional<TexelFormat> texelFormat(const VkFormat format,
            const backend::FrameEncoding encoding) noexcept {
        TexelFormat result;
        switch (format) {
            case VK_FORMAT_R8G8B8A8_UNORM:
            case VK_FORMAT_R8G8B8A8_SRGB:
            case VK_FORMAT_A8B8G8R8_UNORM_PACK32:
            case VK_FORMAT_A8B8G8R8_SRGB_PACK32:
                result.layout = TexelFormat::Layout::Rgba8;
                break;
            case VK_FORMAT_B8G8R8A8_UNORM:
            case VK_FORMAT_B8G8R8A8_SRGB:
                result.layout = TexelFormat::Layout::Bgra8;
                break;
            case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
                result.layout = TexelFormat::Layout::A2B10G10R10;
                break;
            case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
                result.layout = TexelFormat::Layout::A2R10G10B10;
                break;
            case VK_FORMAT_R16G16B16A16_SFLOAT:
                result.layout = TexelFormat::Layout::Rgba16f;
                result.bytesPerTexel = 8;
                break;
            default:
                return std::nullopt;
        }
        switch (encoding) {
            case backend::FrameEncoding::ScRgbLinear:
                result.transfer = TexelFormat::Transfer::LinearScRgb;
                break;
            case backend::FrameEncoding::Hdr10Pq:
            case backend::FrameEncoding::Hdr10PqPacked:
                result.transfer = TexelFormat::Transfer::Pq;
                break;
            case backend::FrameEncoding::Sdr8:
            case backend::FrameEncoding::SdrHighPrecision:
                result.transfer = TexelFormat::Transfer::Srgb;
                break;
        }
        return result;
    }

    void encodeTexel(const TexelFormat& format, const uint32_t srgb, std::byte* texel) noexcept {
        const std::array<uint32_t, 3> bytes{(srgb >> 16) & 0xFF, (srgb >> 8) & 0xFF, srgb & 0xFF};
        std::array<double, 3> value{};
        for (size_t channel = 0; channel < 3; ++channel)
            value[channel] = static_cast<double>(bytes[channel]) / 255.0;
        if (format.transfer != TexelFormat::Transfer::Srgb) {
            std::array<double, 3> linear{};
            for (size_t channel = 0; channel < 3; ++channel)
                linear[channel] = srgbToLinear(value[channel]);
            if (format.transfer == TexelFormat::Transfer::LinearScRgb) {
                // scRGB places 80 nits at 1.0; keep SDR reference white.
                for (size_t channel = 0; channel < 3; ++channel)
                    value[channel] = linear[channel] * sdrReferenceWhiteNits / 80.0;
            } else {
                // BT.709 to BT.2020 primaries, then ST 2084 at reference white.
                const std::array<double, 3> bt2020{
                    0.6274 * linear[0] + 0.3293 * linear[1] + 0.0433 * linear[2],
                    0.0691 * linear[0] + 0.9195 * linear[1] + 0.0114 * linear[2],
                    0.0164 * linear[0] + 0.0880 * linear[1] + 0.8956 * linear[2],
                };
                for (size_t channel = 0; channel < 3; ++channel)
                    value[channel] = pq(bt2020[channel] * sdrReferenceWhiteNits);
            }
        }
        const auto byte8 = [](const double component) {
            return static_cast<uint32_t>(std::lround(std::clamp(component, 0.0, 1.0) * 255.0));
        };
        uint64_t packed = 0;
        switch (format.layout) {
            case TexelFormat::Layout::Rgba8:
                packed = byte8(value[0]) | (byte8(value[1]) << 8) | (byte8(value[2]) << 16) | 0xFF000000U;
                break;
            case TexelFormat::Layout::Bgra8:
                packed = byte8(value[2]) | (byte8(value[1]) << 8) | (byte8(value[0]) << 16) | 0xFF000000U;
                break;
            case TexelFormat::Layout::A2B10G10R10:
                packed = unorm10(value[0]) | (unorm10(value[1]) << 10) | (unorm10(value[2]) << 20) |
                    (3U << 30);
                break;
            case TexelFormat::Layout::A2R10G10B10:
                packed = unorm10(value[2]) | (unorm10(value[1]) << 10) | (unorm10(value[0]) << 20) |
                    (3U << 30);
                break;
            case TexelFormat::Layout::Rgba16f:
                packed = static_cast<uint64_t>(half(static_cast<float>(value[0]))) |
                    (static_cast<uint64_t>(half(static_cast<float>(value[1]))) << 16) |
                    (static_cast<uint64_t>(half(static_cast<float>(value[2]))) << 32) |
                    (static_cast<uint64_t>(half(1.0F)) << 48);
                break;
        }
        // Vulkan packed and component formats are stored little-endian here.
        for (uint32_t index = 0; index < format.bytesPerTexel; ++index)
            texel[index] = static_cast<std::byte>((packed >> (index * 8)) & 0xFF);
    }

    Canvas::Canvas(const uint32_t width, const uint32_t height, const uint32_t background)
        : canvasWidth(width), canvasHeight(height), data(static_cast<size_t>(width) * height, background) {}

    uint32_t Canvas::pixel(const uint32_t x, const uint32_t y) const noexcept {
        return x < this->canvasWidth && y < this->canvasHeight
            ? this->data[static_cast<size_t>(y) * this->canvasWidth + x] : 0;
    }

    void Canvas::fill(const int32_t x, const int32_t y, const int32_t width,
            const int32_t height, const uint32_t colour) noexcept {
        const int32_t x0 = std::max(0, x);
        const int32_t y0 = std::max(0, y);
        const int32_t x1 = std::min(static_cast<int32_t>(this->canvasWidth), x + width);
        const int32_t y1 = std::min(static_cast<int32_t>(this->canvasHeight), y + height);
        if (x1 <= x0)
            return;
        for (int32_t row = y0; row < y1; ++row) {
            const auto start = static_cast<ptrdiff_t>(row) * this->canvasWidth + x0;
            std::fill_n(this->data.begin() + start, x1 - x0, colour);
        }
    }

    void Canvas::blend(const int32_t x, const int32_t y, const uint32_t colour,
            const uint32_t coverage) noexcept {
        if (x < 0 || y < 0 || x >= static_cast<int32_t>(this->canvasWidth) ||
                y >= static_cast<int32_t>(this->canvasHeight) || coverage == 0)
            return;
        const auto index = static_cast<size_t>(y) * this->canvasWidth + static_cast<size_t>(x);
        auto& target = this->data[index];
        uint32_t result = 0;
        for (const uint32_t shift : {16U, 8U, 0U}) {
            const auto from = static_cast<int32_t>((target >> shift) & 0xFF);
            const auto to = static_cast<int32_t>((colour >> shift) & 0xFF);
            const auto mixed = from + (to - from) * static_cast<int32_t>(coverage) / 255;
            result |= static_cast<uint32_t>(mixed) << shift;
        }
        target = result;
    }

    size_t Canvas::text(const size_t face, const int32_t x, const int32_t y,
            const std::string_view value, const uint32_t colour, const size_t maxCells) noexcept {
        const auto& font = overlay_font::faces[std::min(face, overlay_font::faces.size() - 1)];
        size_t cells = 0;
        for (size_t position = 0; position < value.size() && cells < maxCells; ++cells) {
            const auto& glyph = font.glyphs[glyphIndex(decode(value, position))];
            const int32_t originX = x + static_cast<int32_t>(cells * font.advance) + glyph.x;
            const int32_t originY = y + glyph.y;
            for (uint32_t row = 0; row < glyph.height; ++row) {
                for (uint32_t column = 0; column < glyph.width; ++column) {
                    const uint32_t index = row * glyph.width + column;
                    const uint8_t pair = font.coverage[glyph.offset + index / 2];
                    const uint32_t nibble = index % 2 ? pair >> 4 : pair & 0x0F;
                    this->blend(originX + static_cast<int32_t>(column),
                        originY + static_cast<int32_t>(row), colour, nibble * 17);
                }
            }
        }
        return cells;
    }

    namespace {
        void drawFrameGraph(Canvas& canvas, const size_t face, const int32_t left, const int32_t graphTop,
                const int32_t contentWidth, const int32_t graphHeight, const std::span<const float> realGraph,
                const bool showScale) {
            if (contentWidth < 3 || graphHeight < 4)
                return;
            canvas.fill(left, graphTop, contentWidth, graphHeight, panelBorder);
            canvas.fill(left + 1, graphTop + 1, contentWidth - 2, graphHeight - 2,
                graphBackground);
            const auto inner = static_cast<size_t>(contentWidth - 2);
            const int32_t floor = graphTop + graphHeight - 2;
            const int32_t usable = graphHeight - 3;
            std::vector<float> nonzero;
            for (const auto value : realGraph)
                if (value > 0.0F)
                    nonzero.push_back(value);
            double typical = 1000.0 / 30.0 / 2.0;
            if (!nonzero.empty()) {
                std::nth_element(nonzero.begin(), nonzero.begin() +
                    static_cast<ptrdiff_t>(nonzero.size() / 2), nonzero.end());
                typical = nonzero[nonzero.size() / 2];
            }
            // Typical frames sit at half height; anything twice as
            // long reaches the top and is drawn as a hitch.
            const double scale = std::clamp(typical * 2.0, 4.0, 250.0);
            const int32_t guide = floor - usable / 2;
            for (int32_t x = 0; x < static_cast<int32_t>(inner); x += 3)
                canvas.fill(left + 1 + x, guide, std::min(2, static_cast<int32_t>(inner) - x), 1, graphGuide);
            const auto heightFor = [&](const float value) {
                return static_cast<int32_t>(std::lround(
                    std::min(1.0, static_cast<double>(value) / scale) * usable));
            };
            const size_t samples = std::min(inner, realGraph.size());
            for (size_t column = 0; column < samples; ++column) {
                const int32_t x = left + 1 + static_cast<int32_t>(column);
                const float value = realGraph[column];
                if (value <= 0.0F)
                    continue;
                const int32_t bar = std::max(1, heightFor(value));
                const bool hitch = value > scale;
                canvas.fill(x, floor - bar + 1, 1, bar,
                    hitch ? toneColour(Tone::Warning) : realBar);
                canvas.fill(x, floor - bar + 1, 1, 1,
                    hitch ? toneColour(Tone::Warning) : toneColour(Tone::Real));
            }
            if (showScale) {
                const auto label = whole(scale) + " ms";
                const auto labelCells = utf8Length(label);
                const auto labelWidth = static_cast<int32_t>((labelCells + 1) * faceMetrics(face).advance);
                canvas.text(face, left + contentWidth - labelWidth, graphTop + 1,
                    label, toneColour(Tone::Muted), labelCells);
            }
        }

        void drawBar(Canvas& canvas, const PanelGeometry& geometry, const size_t face,
                const std::vector<Line>& fields, const std::span<const float> realGraph) {
            const auto metrics = faceMetrics(face);
            const auto advance = static_cast<int32_t>(metrics.advance);
            const auto y = static_cast<int32_t>(geometry.padding);
            for (const auto& placed : geometry.barFields) {
                int32_t x = static_cast<int32_t>(placed.x);
                const auto write = [&](std::string_view value, const Tone tone) {
                    x += static_cast<int32_t>(canvas.text(face, x, y, value, toneColour(tone), value.size())) * advance;
                };
                const auto& field = fields[placed.line];
                if (placed.compact) {
                    write(field.compactText, field.runs.front().tone);
                } else if (field.kind == Line::Kind::Graph) {
                    const auto width = static_cast<int32_t>(geometry.graphWidth);
                    drawFrameGraph(canvas, face, x, y, width, metrics.line, realGraph, false);
                } else {
                    if (!field.label.empty()) {
                        write(field.label, field.labelTone);
                        x += advance;
                    }
                    for (const auto& run : field.runs)
                        write(run.text, run.tone);
                }
            }
        }
    }

    Canvas renderPanel(const PanelGeometry& geometry, const size_t face, const std::vector<Line>& lines,
            const std::span<const float> realGraph) {
        const auto metrics = faceMetrics(face);
        Canvas canvas(geometry.width, geometry.height, panelBackground);
        const auto width = static_cast<int32_t>(geometry.width);
        if (geometry.style == ls::OverlayStyle::FpsOnly) {
            if (!lines.empty()) {
                const auto& reading = lines.front();
                const auto textWidth = static_cast<int32_t>(reading.label.size() * metrics.advance);
                canvas.text(face, (width - textWidth) / 2, static_cast<int32_t>(geometry.padding),
                    reading.label, toneColour(reading.labelTone), reading.label.size());
            }
            return canvas;
        }
        if (geometry.style == ls::OverlayStyle::Bar) {
            drawBar(canvas, geometry, face, lines, realGraph);
            return canvas;
        }
        constexpr auto cells = columns;
        const auto left = static_cast<int32_t>(geometry.padding);
        auto y = left;
        const auto advance = static_cast<int32_t>(metrics.advance);
        const auto contentWidth = static_cast<int32_t>(geometry.graphWidth);
        const auto drawRuns = [&](const std::vector<TextRun>& runs, size_t column, size_t budget) {
            size_t total = 0;
            for (const auto& run : runs)
                total += utf8Length(run.text);
            const bool shorten = total > budget;
            size_t remaining = shorten ? budget - 1 : budget;
            for (const auto& run : runs) {
                if (remaining == 0)
                    break;
                const auto length = utf8Length(run.text);
                const auto shown = std::min(length, remaining);
                canvas.text(face, left + static_cast<int32_t>(column) * advance, y,
                    std::string_view(run.text).substr(0, utf8Prefix(run.text, shown)),
                    toneColour(run.tone), shown);
                column += shown;
                remaining -= shown;
            }
            if (shorten)
                canvas.text(face, left + static_cast<int32_t>(column) * advance, y,
                    "…", toneColour(Tone::Muted), 1);
        };

        for (const auto& line : lines) {
            switch (line.kind) {
                case Line::Kind::Header: {
                    canvas.text(face, left, y, line.label, toneColour(Tone::Accent), cells);
                    const size_t used = utf8Length(line.label) + 2;
                    if (!line.runs.empty() && used < cells) {
                        const auto& name = line.runs.front().text;
                        const size_t budget = cells - used;
                        const size_t length = std::min(utf8Length(name), budget);
                        std::vector<TextRun> runs{line.runs.front()};
                        drawRuns(runs, cells - length, budget >= utf8Length(name) ? length : budget);
                    }
                    const int32_t divider = y + static_cast<int32_t>(metrics.line + metrics.gap / 2);
                    canvas.fill(left, divider, contentWidth, 1, panelBorder);
                    break;
                }
                case Line::Kind::Text:
                    canvas.text(face, left, y, line.label, toneColour(line.labelTone), labelColumns - 1);
                    drawRuns(line.runs, labelColumns, cells - labelColumns);
                    break;
                case Line::Kind::Graph: {
                    const int32_t graphTop = y + static_cast<int32_t>(metrics.gap / 2);
                    const auto graphHeight = static_cast<int32_t>(graphRows * metrics.line);
                    drawFrameGraph(canvas, face, left, graphTop, contentWidth, graphHeight, realGraph, true);
                    break;
                }
            }
            y += static_cast<int32_t>(lineHeight(line, metrics));
        }
        return canvas;
    }

}

    void OverlayFrameHistory::push(const uint64_t value) noexcept {
        const auto index = this->head.load(std::memory_order_relaxed);
        this->entries[index % capacity].store(value, std::memory_order_relaxed);
        this->head.store(index + 1, std::memory_order_release);
    }

    void OverlayFrameHistory::snapshot(std::vector<uint64_t>& out) const {
        out.clear();
        const auto end = this->head.load(std::memory_order_acquire);
        // Leave slack so a concurrent writer cannot lap the oldest copied entry.
        const auto count = std::min<uint64_t>(end, capacity - 256);
        out.reserve(count);
        for (uint64_t index = end - count; index < end; ++index)
            out.push_back(this->entries[index % capacity].load(std::memory_order_relaxed));
    }

    namespace {
        constexpr auto refreshInterval = std::chrono::milliseconds(100);
        constexpr uint64_t rateWindow = 1'000'000'000;
        constexpr uint64_t graphWindow = 3'000'000'000;

        bool shaderLayerRequested() {
            const char* enabled = std::getenv("ENABLE_VKBASALT");
            if (enabled && std::string_view(enabled) == "1")
                return true;
            const char* layers = std::getenv("VK_INSTANCE_LAYERS");
            return layers && std::string_view(layers).find("VK_LAYER_VKBASALT_post_processing") !=
                std::string_view::npos;
        }
    }

    std::unique_ptr<PerformanceOverlay> PerformanceOverlay::create(const vk::Vulkan& vk,
            const Target& target) {
        const auto format = overlay_detail::texelFormat(target.format, target.encoding);
        if (!format) {
            std::cerr << "MAKO Renderer: MAKO Overlay unavailable for swapchain format "
                      << static_cast<uint32_t>(target.format) << '\n';
            return nullptr;
        }
        return std::unique_ptr<PerformanceOverlay>(new PerformanceOverlay(vk, target, *format));
    }

    PerformanceOverlay::PerformanceOverlay(const vk::Vulkan& vk, const Target& target,
            const overlay_detail::TexelFormat texelFormat)
        : images(target.images.begin(), target.images.end()), extent(target.extent),
          texelFormat(texelFormat), telemetryPaths(target.telemetryPaths),
          shadersRequested(shaderLayerRequested()), shaderLayerLoaded(target.shaderLayerLoaded),
          profileMetadataPath(target.profileMetadataPath), device(vk.dev()),
          waitForFences(vk.df().WaitForFences), vulkan(&vk) {
        if (const char* path = std::getenv("VKBASALT_CONFIG_FILE"))
            this->shaderConfigPath = path;
        this->slots.resize(this->images.size());
        // A translucent panel copies the game's pixels under the panel
        // into a storage image of the same texel size, blends there with a
        // compute shader and copies the result back.
        this->blendFormat = texelFormat.layout == overlay_detail::TexelFormat::Layout::Rgba16f
            ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_R32_UINT;
        constexpr VkFormatFeatureFlags storage = VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT |
            VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        if (!target.imagesReadable)
            this->blendUnavailableReason = "swapchain images do not allow transfer reads";
        else if (!vk.queueFamilySupports(VK_QUEUE_COMPUTE_BIT))
            this->blendUnavailableReason = "the present queue has no compute support";
        else if (!vk.supportsOptimalTilingFormatFeatures(target.format, VK_FORMAT_FEATURE_TRANSFER_SRC_BIT) ||
                !vk.supportsOptimalTilingFormatFeatures(this->blendFormat, storage))
            this->blendUnavailableReason = "the GPU lacks the blend's transfer or storage formats";
        this->blendAvailable.store(this->blendUnavailableReason == nullptr, std::memory_order_relaxed);
    }

    PerformanceOverlay::~PerformanceOverlay() {
        this->stopWorker();
        // Copies wait only for the game's frame; bound teardown regardless.
        for (auto& slot : this->slots) {
            if (!slot.submitted || !slot.fence)
                continue;
            const VkFence fence = slot.fence->handle();
            this->waitForFences(this->device, 1, &fence, VK_TRUE, 100'000'000);
        }
    }

    void PerformanceOverlay::stopWorker() {
        if (!this->worker.joinable())
            return;
        this->worker.request_stop();
        this->wake.notify_all();
        this->worker.join();
    }

    void PerformanceOverlay::setActive(const bool value) {
        if (value == this->running)
            return;
        if (!value) {
            this->stopWorker();
            this->running = false;
            // A later enable waits for a fresh panel instead of showing a stale one.
            this->currentStaging.reset();
            // Panel versions restart from 1, so a kept blend image must not
            // match a new version and skip its upload.
            if (this->blend.images)
                this->blend.images->uploadedVersion = 0;
            std::lock_guard lock(this->panelMutex);
            this->panelTexels = {};
            this->panelVersion = 0;
            return;
        }
        // Time spent Off is not a frame interval; start a fresh history.
        this->realFrames.clear();
        this->outputFrames.clear();
        this->skippedFrames.clear();
        this->running = true;
        this->worker = std::jthread([this](const std::stop_token stop) { this->run(stop); });
    }

    void PerformanceOverlay::observeApplicationFrame(
            const std::chrono::steady_clock::time_point now) noexcept {
        this->realFrames.push(overlay_detail::nanoseconds(now) & overlay_detail::frameMask);
    }

    void PerformanceOverlay::observeSkippedGeneratedFrames(const size_t count) noexcept {
        if (!this->running || count == 0)
            return;
        this->skippedFrames.push(overlay_detail::skippedEvent(
            overlay_detail::nanoseconds(std::chrono::steady_clock::now()), count));
    }

    void PerformanceOverlay::publishStatus(PerformanceOverlayStatus value) {
        std::lock_guard lock(this->statusMutex);
        this->status = std::move(value);
    }

    void PerformanceOverlay::run(const std::stop_token stop) {
        while (!stop.stop_requested()) {
            const auto now = std::chrono::steady_clock::now();
            // A failed redraw keeps the last panel; the worker keeps running.
            try {
                this->renderOnce(now);
            } catch (const std::exception& error) {
                if (!this->renderFailureLogged)
                    std::cerr << "MAKO Renderer: MAKO Overlay render failed: " << error.what() << '\n';
                this->renderFailureLogged = true;
            } catch (...) {
                if (!this->renderFailureLogged)
                    std::cerr << "MAKO Renderer: MAKO Overlay render failed\n";
                this->renderFailureLogged = true;
            }
            std::unique_lock lock(this->wakeMutex);
            this->wake.wait_until(lock, stop, now + refreshInterval, [] { return false; });
        }
    }

    void PerformanceOverlay::sampleTelemetry(const std::chrono::steady_clock::time_point now) {
        if (now >= this->nextTelemetry) {
            // Each source fails alone: an unreadable one leaves only its own
            // readings unknown, which the panel shows as Unavailable.
            present_diagnostics::GpuTelemetry gpu;
            try {
                gpu = present_diagnostics::readGpuTelemetry(this->telemetryPaths);
            } catch (...) {
                gpu = {};
            }
            if (this->telemetryPaths.nvidiaPciBusId) {
                try {
                    if (!this->nvidia)
                        this->nvidia.emplace(*this->telemetryPaths.nvidiaPciBusId);
                    present_diagnostics::mergeGpuTelemetry(gpu, this->nvidia->read());
                    if (!this->nvidia->failure().empty() && !this->nvidiaFailureLogged) {
                        std::cerr << "MAKO Renderer: MAKO Overlay has no NVIDIA GPU telemetry: "
                                  << this->nvidia->failure() << '\n';
                        this->nvidiaFailureLogged = true;
                    }
                } catch (...) {
                    // Readings already merged from sysfs remain.
                }
            }
            this->telemetry.gpuBusyPercent = gpu.busyPercent;
            this->telemetry.gpuFrequencyHz = gpu.frequencyHz;
            this->telemetry.gpuTemperatureMc = gpu.temperatureMc;
            this->telemetry.gpuPowerUw = gpu.powerUw;
            this->telemetry.vramUsedBytes = gpu.vramUsedBytes;
            this->telemetry.vramTotalBytes = gpu.vramTotalBytes;
            this->telemetry.gttUsedBytes = gpu.gttUsedBytes;
            this->telemetry.gttTotalBytes = gpu.gttTotalBytes;
            std::optional<present_diagnostics::CpuTicks> cpu;
            try {
                cpu = present_diagnostics::readCpuTicks(this->telemetryPaths);
            } catch (...) {
                cpu.reset();
            }
            const auto busy = [](const present_diagnostics::SystemCpuTicks& current,
                    const present_diagnostics::SystemCpuTicks& previous) -> std::optional<double> {
                if (current.total <= previous.total || current.busy < previous.busy)
                    return std::nullopt;
                return 100.0 * static_cast<double>(current.busy - previous.busy) /
                    static_cast<double>(current.total - previous.total);
            };
            this->telemetry.cpuPercent.reset();
            this->telemetry.busiestCorePercent.reset();
            // Load needs two samples; the first readable one only starts measuring.
            this->telemetry.cpuMeasuring = cpu.has_value() && !this->previousCpu;
            if (cpu && this->previousCpu) {
                this->telemetry.cpuPercent = busy(cpu->total, this->previousCpu->total);
                if (cpu->cores.size() == this->previousCpu->cores.size())
                    for (size_t core = 0; core < cpu->cores.size(); ++core)
                        if (const auto value = busy(cpu->cores[core], this->previousCpu->cores[core]))
                            this->telemetry.busiestCorePercent = std::max(
                                this->telemetry.busiestCorePercent.value_or(0.0), *value);
            }
            this->previousCpu = std::move(cpu);
            this->nextTelemetry = now + std::chrono::seconds(1);
        }
        if (now >= this->nextShaders) {
            this->telemetry.shadersRequested = this->shadersRequested;
            this->telemetry.shadersLoaded = this->shaderLayerLoaded;
            this->telemetry.shaderLabels.clear();
            if (this->shaderLayerLoaded && !this->shaderConfigPath.empty()) {
                try {
                    const auto content = ls::readVkBasaltConfiguration(this->shaderConfigPath);
                    for (const auto& effect : ls::vkBasaltEffects(content))
                        this->telemetry.shaderLabels.push_back(ls::vkBasaltEffectLabel(effect));
                } catch (...) {
                    // An unreadable configuration still reports Shaders as On.
                    this->telemetry.shaderLabels.clear();
                }
            }
            // Decky renames profiles while games run; reread only on change.
            if (!this->profileMetadataPath.empty()) {
                std::error_code error;
                const auto time = std::filesystem::last_write_time(this->profileMetadataPath, error);
                const std::optional<std::filesystem::file_time_type> seen =
                    error ? std::nullopt : std::optional(time);
                if (seen != this->profileNamesTime) {
                    this->profileNames = seen ? ls::readProfileDisplayNames(this->profileMetadataPath)
                                              : ls::ProfileDisplayNames{};
                    this->profileNamesTime = seen;
                }
            }
            this->nextShaders = now + std::chrono::seconds(2);
        }
    }

    void PerformanceOverlay::renderOnce(const std::chrono::steady_clock::time_point now) {
        std::optional<PerformanceOverlayStatus> current;
        {
            std::lock_guard lock(this->statusMutex);
            current = this->status;
        }
        if (!current)
            return;
        const auto style = this->style.load(std::memory_order_relaxed);
        const auto nowNs = overlay_detail::nanoseconds(now);
        this->outputFrames.snapshot(this->outputScratch);
        overlay_detail::Metrics metrics;
        if (style == ls::OverlayStyle::FpsOnly) {
            metrics.outputFps = overlay_detail::frameWindow({}, this->outputScratch, {}, nowNs, rateWindow).outputFps;
        } else {
            this->sampleTelemetry(now);
            current->profileName = ls::profileListLabel(current->profileName, this->profileNames);
            this->realFrames.snapshot(this->realScratch);
            this->skippedFrames.snapshot(this->skippedScratch);
            const auto rates = overlay_detail::frameWindow(this->realScratch, this->outputScratch,
                this->skippedScratch, nowNs, rateWindow);
            const auto longWindow = overlay_detail::frameWindow(this->realScratch, this->outputScratch,
                this->skippedScratch, nowNs, graphWindow);
            metrics = this->telemetry;
            metrics.realFps = rates.realFps;
            metrics.outputFps = rates.outputFps;
            metrics.generatedFps = rates.generatedFps;
            metrics.skippedFps = rates.skippedFps;
            metrics.realFrameMs = rates.realFrameMs;
            metrics.outputFrameMs = rates.outputFrameMs;
            metrics.realMaxMs = longWindow.realMaxMs;
        }
        const auto lines = overlay_detail::overlayLines(*current, metrics, style);

        // Keep room for FPS and the inline graph before adding optional bar fields.
        size_t face = overlay_detail::faceForExtent(this->extent,
            static_cast<ls::OverlaySize>(this->size.load(std::memory_order_relaxed)));
        auto geometry = overlay_detail::panelGeometry(face, lines, style, this->extent.width);
        while (face > 0 && ((style == ls::OverlayStyle::Bar &&
                    this->extent.width < 16U * overlay_font::faces[face].advance) ||
                geometry.width > this->extent.width ||
                geometry.height > this->extent.height)) {
            --face;
            geometry = overlay_detail::panelGeometry(face, lines, style, this->extent.width);
        }
        // Only real frames are graphed: generated outputs are submitted in
        // batches and spaced by FIFO, so their submit times are not display gaps.
        const auto realGraph = overlay_detail::frameGraph(this->realScratch, nowNs, graphWindow, geometry.graphSamples());
        // Build the pipeline on the worker before publishing a translucent panel.
        const auto requested = this->opacity.load(std::memory_order_relaxed);
        const bool translucent = requested < 100 &&
            this->blendAvailable.load(std::memory_order_relaxed) &&
            this->prepareBlendPipeline();
        if (requested < 100 && this->blendUnavailableReason && !this->opaqueNoticeLogged) {
            std::cerr << "MAKO Renderer: MAKO Overlay draws an opaque panel: "
                      << this->blendUnavailableReason << '\n';
            this->opaqueNoticeLogged = true;
        }
        const auto canvas = overlay_detail::renderPanel(geometry, face, lines, realGraph);

        // The layout follows the lower format; the transfer follows MAKO's
        // current colour classification for this swapchain.
        auto format = this->texelFormat;
        if (const auto classified = overlay_detail::texelFormat(VK_FORMAT_R8G8B8A8_UNORM, current->encoding))
            format.transfer = classified->transfer;
        const auto bytes = format.bytesPerTexel;
        this->workerTexels.resize(canvas.pixels().size() * bytes);
        const auto transferKey = static_cast<uint32_t>(format.transfer) << 24;
        for (size_t index = 0; index < canvas.pixels().size(); ++index) {
            const uint32_t colour = canvas.pixels()[index] & 0xFFFFFF;
            auto& cached = this->encodeCache[(colour * 2654435761U) >> 24];
            const uint32_t key = colour | transferKey | 0x80000000U;
            if (cached.first != key) {
                std::array<std::byte, 8> texel{};
                overlay_detail::encodeTexel(format, colour, texel.data());
                uint64_t packed = 0;
                for (uint32_t byte = 0; byte < bytes; ++byte)
                    packed |= static_cast<uint64_t>(texel[byte]) << (byte * 8);
                cached = {key, packed};
            }
            for (uint32_t byte = 0; byte < bytes; ++byte)
                this->workerTexels[index * bytes + byte] =
                    static_cast<std::byte>((cached.second >> (byte * 8)) & 0xFF);
        }
        std::lock_guard lock(this->panelMutex);
        std::swap(this->panelTexels, this->workerTexels);
        this->panelExtent = {canvas.width(), canvas.height()};
        this->panelStyle = style;
        this->panelOpacityPercent = translucent ? requested : 100;
        ++this->panelVersion;
    }

    bool PerformanceOverlay::submissionDone(const vk::Vulkan& vk, const size_t slotIndex,
            const uint64_t serial) const {
        if (serial == 0)
            return true;
        const auto& slot = this->slots[slotIndex];
        // A reused slot already proved its earlier copy complete. Otherwise
        // its fence covers every earlier copy submitted to this queue.
        if (slot.serial != serial || !slot.submitted)
            return true;
        return slot.fence->wait(vk, 0);
    }

    bool PerformanceOverlay::stagingIdle(const vk::Vulkan& vk, const size_t index) const {
        const auto& candidate = this->staging[index];
        return !candidate.buffer || this->submissionDone(vk, candidate.lastSlot, candidate.lastSerial);
    }

    bool PerformanceOverlay::slotsIdle(const vk::Vulkan& vk) const {
        return std::all_of(this->slots.begin(), this->slots.end(), [&](const Slot& slot) {
            return !slot.submitted || slot.fence->wait(vk, 0);
        });
    }

    void PerformanceOverlay::disableBlend(const char* reason) noexcept {
        this->blendAvailable.store(false, std::memory_order_relaxed);
        try {
            std::cerr << "MAKO Renderer: MAKO Overlay draws an opaque panel: " << reason << '\n';
        } catch (...) {
        }
    }

    bool PerformanceOverlay::prepareBlendPipeline() noexcept {
        if (this->blendPipelineReady.load(std::memory_order_acquire))
            return true;
        try {
            std::span<const uint32_t> code = embedded::overlayBlend8Spirv;
            if (this->texelFormat.layout == overlay_detail::TexelFormat::Layout::Rgba16f)
                code = embedded::overlayBlendRgba16fSpirv;
            else if (this->texelFormat.layout == overlay_detail::TexelFormat::Layout::A2B10G10R10 ||
                    this->texelFormat.layout == overlay_detail::TexelFormat::Layout::A2R10G10B10)
                code = embedded::overlayBlendPacked10Spirv;
            // The pipeline cache is internally synchronized, so building on
            // the worker does not race the game's or MAKO's other pipelines.
            this->blendShader.emplace(*this->vulkan, code, 0, 2, 0, 0, sizeof(uint32_t));
            this->blendPipelineReady.store(true, std::memory_order_release);
            return true;
        } catch (const std::exception& error) {
            this->disableBlend(error.what());
        } catch (...) {
            this->disableBlend("the blend pipeline could not be created");
        }
        return false;
    }

    void PerformanceOverlay::reserveBlend(const vk::Vulkan& vk, const VkExtent2D extent) {
        auto& blend = this->blend;
        std::erase_if(blend.retired, [&](const BlendImages& retired) {
            return this->submissionDone(vk, retired.lastSlot, retired.lastSerial);
        });
        if (blend.images && extent.width <= blend.images->capacity.width &&
                extent.height <= blend.images->capacity.height)
            return;
        // Rows come and go with the panel's contents; round up so that
        // small changes reuse the same images. Size a replacement to the current
        // shape so a wide bar never inherits a tall rectangle's unused height.
        const auto round = [](const uint32_t value) { return (value + 63) / 64 * 64; };
        const VkExtent2D capacity{round(extent.width), round(extent.height)};
        constexpr VkImageUsageFlags usage = VK_IMAGE_USAGE_STORAGE_BIT |
            VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        BlendImages next;
        next.pool.emplace(vk, vk::Limits{.sets = 1, .storage_images = 2});
        next.backdrop.emplace(vk, capacity, this->blendFormat, usage);
        next.panel.emplace(vk, capacity, this->blendFormat, usage);
        next.set.emplace(vk, *next.pool, *this->blendShader,
            std::vector<ls::R<const vk::Image>>{},
            std::vector<ls::R<const vk::Image>>{*next.backdrop, *next.panel},
            std::vector<ls::R<const vk::Sampler>>{}, std::vector<ls::R<const vk::Buffer>>{});
        next.capacity = capacity;
        if (blend.images)
            blend.retired.push_back(std::move(*blend.images));
        blend.images = std::move(next);
    }

    void PerformanceOverlay::recordBlend(const vk::Vulkan& vk, const VkCommandBuffer command,
            const uint32_t imageIndex, const size_t stagingIndex,
            const overlay_detail::Placement& placement) {
        auto& target = *this->blend.images;
        const auto& source = this->staging[stagingIndex];
        const VkImage image = this->images[imageIndex];
        const VkImageSubresourceRange range{
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1,
        };
        const VkImageSubresourceLayers layers{
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .mipLevel = 0,
            .baseArrayLayer = 0,
            .layerCount = 1,
        };
        const auto imageBarrier = [&](const VkImage handle, const VkImageLayout from,
                const VkImageLayout to, const VkAccessFlags srcAccess, const VkAccessFlags dstAccess) {
            return VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .srcAccessMask = srcAccess,
                .dstAccessMask = dstAccess,
                .oldLayout = from,
                .newLayout = to,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = handle,
                .subresourceRange = range,
            };
        };

        // Earlier blends on this queue finish with the shared images. The
        // semaphore waits target the transfer stage, so the game's image
        // keeps the frame's contents when it becomes a transfer source.
        const VkMemoryBarrier previous{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
        };
        std::array<VkImageMemoryBarrier, 3> barriers{};
        uint32_t barrierCount = 0;
        barriers[barrierCount++] = imageBarrier(image, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0, VK_ACCESS_TRANSFER_READ_BIT);
        if (!target.initialized)
            for (const auto* owned : {&*target.backdrop, &*target.panel})
                barriers[barrierCount++] = imageBarrier(owned->handle(), VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
        vk.df().CmdPipelineBarrier(command,
            VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &previous, 0, nullptr,
            barrierCount, barriers.data());

        // The panel changes about ten times per second; upload it only then.
        if (target.uploadedVersion != source.version || target.uploadedStaging != stagingIndex) {
            const VkBufferImageCopy colour{
                .bufferOffset = 0,
                .bufferRowLength = source.extent.width,
                .bufferImageHeight = source.extent.height,
                .imageSubresource = layers,
                .imageOffset = {0, 0, 0},
                .imageExtent = {source.extent.width, source.extent.height, 1},
            };
            vk.df().CmdCopyBufferToImage(command, source.buffer->handle(), target.panel->handle(),
                VK_IMAGE_LAYOUT_GENERAL, 1, &colour);
            target.uploadedVersion = source.version;
            target.uploadedStaging = stagingIndex;
        }
        const VkExtent3D region{placement.extent.width, placement.extent.height, 1};
        const VkImageCopy under{
            .srcSubresource = layers,
            .srcOffset = {placement.offset.x, placement.offset.y, 0},
            .dstSubresource = layers,
            .dstOffset = {0, 0, 0},
            .extent = region,
        };
        vk.df().CmdCopyImage(command, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            target.backdrop->handle(), VK_IMAGE_LAYOUT_GENERAL, 1, &under);

        const VkMemoryBarrier toCompute{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
        };
        vk.df().CmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &toCompute, 0, nullptr, 0, nullptr);
        vk.df().CmdBindPipeline(command, VK_PIPELINE_BIND_POINT_COMPUTE,
            this->blendShader->pipeline());
        const VkDescriptorSet set = target.set->handle();
        vk.df().CmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_COMPUTE,
            this->blendShader->pipelinelayout(), 0, 1, &set, 0, nullptr);
        vk.df().CmdPushConstants(command, this->blendShader->pipelinelayout(),
            VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(source.opacityPercent), &source.opacityPercent);
        vk.df().CmdDispatch(command, (region.width + 7) / 8, (region.height + 7) / 8, 1);

        const VkMemoryBarrier toTransfer{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        };
        const auto destination = imageBarrier(image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
        vk.df().CmdPipelineBarrier(command,
            VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &toTransfer, 0, nullptr, 1, &destination);
        const VkImageCopy back{
            .srcSubresource = layers,
            .srcOffset = {0, 0, 0},
            .dstSubresource = layers,
            .dstOffset = {placement.offset.x, placement.offset.y, 0},
            .extent = region,
        };
        vk.df().CmdCopyImage(command, target.backdrop->handle(), VK_IMAGE_LAYOUT_GENERAL,
            image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &back);
        target.initialized = true;
    }

    VkSemaphore PerformanceOverlay::prepare(const vk::Vulkan& vk, const VkQueue queue,
            const uint32_t imageIndex, const std::span<const VkSemaphore> waits,
            const bool generated) noexcept {
        if (!this->running)
            return VK_NULL_HANDLE;
        this->outputFrames.push((overlay_detail::nanoseconds(std::chrono::steady_clock::now()) &
            overlay_detail::frameMask) | (generated ? 1U : 0U));
        if (imageIndex >= this->images.size())
            return VK_NULL_HANDLE;
        try {
            // Staging reuse relies on one queue's submission order; change
            // queues only after every earlier copy has completed.
            if (this->queue != queue) {
                if (this->queue != VK_NULL_HANDLE && !this->slotsIdle(vk))
                    return VK_NULL_HANDLE;
                this->queue = queue;
            }
            {
                std::lock_guard lock(this->panelMutex);
                const size_t next = this->currentStaging ? 1 - *this->currentStaging : 0;
                const bool newer = this->panelVersion != 0 && (!this->currentStaging ||
                    this->staging[*this->currentStaging].version != this->panelVersion);
                if (newer && this->stagingIdle(vk, next)) {
                    auto& target = this->staging[next];
                    const auto size = this->panelTexels.size();
                    if (!target.buffer || target.buffer->length() < size)
                        target.buffer.emplace(vk, this->panelTexels.data(), size,
                            VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
                    else
                        target.buffer->write(vk, this->panelTexels.data(), size);
                    target.extent = this->panelExtent;
                    target.style = this->panelStyle;
                    target.opacityPercent = this->panelOpacityPercent;
                    target.version = this->panelVersion;
                    target.lastSerial = 0;
                    this->currentStaging = next;
                }
            }
            if (!this->currentStaging)
                return VK_NULL_HANDLE;
            auto& source = this->staging[*this->currentStaging];
            auto& slot = this->slots[imageIndex];
            if (!slot.commandBuffer) {
                slot.commandBuffer.emplace(vk);
                slot.semaphore.emplace(vk);
                slot.fence.emplace(vk);
            }
            if (slot.submitted) {
                if (!slot.fence->wait(vk, 0))
                    return VK_NULL_HANDLE;
                slot.fence->reset(vk);
                slot.submitted = false;
            }
            // The worker may still have a redraw pending after a style switch.
            // Use the placement for the raster actually being presented.
            const auto placement = source.style == ls::OverlayStyle::Bar
                ? overlay_detail::barPlacement(this->barPosition, this->extent, source.extent)
                : overlay_detail::panelPlacement(this->rectanglePosition, this->extent, source.extent);
            if (placement.extent.width == 0 || placement.extent.height == 0)
                return VK_NULL_HANDLE;
            // The worker publishes a translucent panel only after the
            // pipeline is ready, so this frame needs at most new images.
            bool translucent = false;
            if (source.opacityPercent < 100 && this->blendAvailable.load(std::memory_order_relaxed) &&
                    this->blendPipelineReady.load(std::memory_order_acquire)) {
                try {
                    this->reserveBlend(vk, source.extent);
                    translucent = true;
                } catch (const std::exception& error) {
                    // Images already in use stay alive until they are idle.
                    this->disableBlend(error.what());
                } catch (...) {
                    this->disableBlend("blend images could not be created");
                }
            }
            if (!translucent)
                this->releaseIdleBlend(vk);

            const VkCommandBuffer command = slot.commandBuffer->handle();
            slot.commandBuffer->begin(vk);
            const VkImageSubresourceRange range{
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .baseMipLevel = 0,
                .levelCount = 1,
                .baseArrayLayer = 0,
                .layerCount = 1,
            };
            const VkImageMemoryBarrier toTransfer{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .srcAccessMask = 0,
                .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = this->images[imageIndex],
                .subresourceRange = range,
            };
            if (translucent) {
                this->recordBlend(vk, command, imageIndex, *this->currentStaging, placement);
            } else {
                // The semaphore waits below target the transfer stage, so this
                // barrier chains with them and preserves the frame's contents.
                vk.df().CmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toTransfer);
                const VkBufferImageCopy region{
                    .bufferOffset = 0,
                    .bufferRowLength = source.extent.width,
                    .bufferImageHeight = source.extent.height,
                    .imageSubresource = {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .mipLevel = 0,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
                    .imageOffset = {placement.offset.x, placement.offset.y, 0},
                    .imageExtent = {placement.extent.width, placement.extent.height, 1},
                };
                vk.df().CmdCopyBufferToImage(command, source.buffer->handle(),
                    this->images[imageIndex], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
            }
            VkImageMemoryBarrier toPresent = toTransfer;
            toPresent.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            toPresent.dstAccessMask = 0;
            toPresent.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            toPresent.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            vk.df().CmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1, &toPresent);
            slot.commandBuffer->end(vk);

            this->waitStages.assign(waits.size(), VK_PIPELINE_STAGE_TRANSFER_BIT);
            const VkSemaphore signal = slot.semaphore->handle();
            const VkSubmitInfo submit{
                .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                .waitSemaphoreCount = static_cast<uint32_t>(waits.size()),
                .pWaitSemaphores = waits.data(),
                .pWaitDstStageMask = this->waitStages.data(),
                .commandBufferCount = 1,
                .pCommandBuffers = &command,
                .signalSemaphoreCount = 1,
                .pSignalSemaphores = &signal,
            };
            const auto result = vk.df().QueueSubmit(queue, 1, &submit, slot.fence->handle());
            if (result != VK_SUCCESS)
                throw ls::vulkan_error(result, "vkQueueSubmit() failed");
            slot.submitted = true;
            slot.serial = ++this->serial;
            source.lastSlot = imageIndex;
            source.lastSerial = slot.serial;
            if (translucent) {
                this->blend.images->lastSlot = imageIndex;
                this->blend.images->lastSerial = slot.serial;
            }
            return signal;
        } catch (const std::exception& error) {
            this->forgetUnsubmittedBlend();
            if (!this->failureLogged) {
                std::cerr << "MAKO Renderer: MAKO Overlay skipped a frame: " << error.what() << '\n';
                this->failureLogged = true;
            }
            return VK_NULL_HANDLE;
        } catch (...) {
            this->forgetUnsubmittedBlend();
            if (!this->failureLogged) {
                std::cerr << "MAKO Renderer: MAKO Overlay skipped a frame\n";
                this->failureLogged = true;
            }
            return VK_NULL_HANDLE;
        }
    }

    void PerformanceOverlay::forgetUnsubmittedBlend() noexcept {
        // A recorded but unsubmitted blend neither initialized the images'
        // layouts nor uploaded the panel; redo both on the next frame.
        if (this->blend.images) {
            this->blend.images->initialized = false;
            this->blend.images->uploadedVersion = 0;
        }
    }

    void PerformanceOverlay::releaseIdleBlend(const vk::Vulkan& vk) {
        auto& blend = this->blend;
        std::erase_if(blend.retired, [&](const BlendImages& retired) {
            return this->submissionDone(vk, retired.lastSlot, retired.lastSerial);
        });
        if (blend.images && this->submissionDone(vk, blend.images->lastSlot, blend.images->lastSerial))
            blend.images.reset();
        // The small pipeline stays until the context ends, so turning the
        // overlay or its opacity back on never recompiles it.
    }

    void PerformanceOverlay::releaseIdleMemory(const vk::Vulkan& vk) noexcept {
        for (size_t index = 0; index < this->staging.size(); ++index) {
            try {
                if (this->staging[index].buffer && this->stagingIdle(vk, index))
                    this->staging[index] = {};
            } catch (const std::exception&) {
                // Retry on a later present; the memory remains accounted.
            }
        }
        try {
            this->releaseIdleBlend(vk);
        } catch (const std::exception&) {
            // Retry on a later present; the memory remains accounted.
        }
    }

}
