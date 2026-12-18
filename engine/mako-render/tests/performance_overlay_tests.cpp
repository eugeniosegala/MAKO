/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "../src/anti_lag.hpp"
#include "performance_overlay.hpp"
#include "overlay_font.hpp"

#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <utility>
#include <span>
#include <chrono>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

using namespace mako::layer;
using namespace mako::layer::overlay_detail;

namespace {

// The overlay runs inside the game's present: its per-frame copy must never
// throw into the present path.
static_assert(noexcept(std::declval<PerformanceOverlay&>().prepare(std::declval<const vk::Vulkan&>(),
    VkQueue{}, 0U, std::span<const VkSemaphore>{}, false)));
static_assert(noexcept(std::declval<PerformanceOverlay&>().observeApplicationFrame(
    std::declval<std::chrono::steady_clock::time_point>())));
static_assert(noexcept(std::declval<PerformanceOverlay&>().observeSkippedGeneratedFrames(1)));

void expect(const bool condition, const std::string_view message) {
    if (condition)
        return;
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
}

uint64_t packed(const TexelFormat& format, const uint32_t colour) {
    std::array<std::byte, 8> texel{};
    encodeTexel(format, colour, texel.data());
    uint64_t value = 0;
    for (uint32_t index = 0; index < format.bytesPerTexel; ++index)
        value |= static_cast<uint64_t>(texel[index]) << (index * 8);
    return value;
}

float halfToFloat(const uint16_t value) {
    const int exponent = (value >> 10) & 0x1F;
    const int mantissa = value & 0x3FF;
    return std::ldexp(1.0F + static_cast<float>(mantissa) / 1024.0F, exponent - 15);
}

std::string joined(const Line& line) {
    std::string text = line.label + "|";
    for (const auto& run : line.runs)
        text += run.text;
    return text;
}

const Line* find(const std::vector<Line>& lines, const std::string_view label) {
    for (const auto& line : lines)
        if (line.label == label)
            return &line;
    return nullptr;
}

bool contains(const std::vector<Line>& lines, const std::string_view text) {
    return std::any_of(lines.begin(), lines.end(), [&](const Line& line) {
        return joined(line).find(text) != std::string::npos;
    });
}

PerformanceOverlayStatus activeStatus() {
    PerformanceOverlayStatus status;
    status.profileName = "Default";
    status.frameGenerationProvisioned = true;
    status.frameGenerationEnabled = true;
    status.frameGenerationActive = true;
    status.model = ls::FrameGenerationModel::MakoFg;
    status.makoFgMode = ls::MakoFgMode::Balanced;
    status.flowScale = 0.8F;
    status.multiplier = 2;
    status.refreshHz = 90;
    status.outputExtent = {1280, 800};
    status.sourceExtent = {1280, 800};
    return status;
}

void testTexelFormats() {
    expect(!texelFormat(VK_FORMAT_R5G6B5_UNORM_PACK16, mako::backend::FrameEncoding::Sdr8),
        "unknown formats keep the overlay hidden");
    const auto bgra = texelFormat(VK_FORMAT_B8G8R8A8_SRGB, mako::backend::FrameEncoding::Sdr8);
    expect(bgra && bgra->bytesPerTexel == 4 && packed(*bgra, 0x0f1720) == 0xff0f1720,
        "BGRA stores nonlinear bytes in blue-green-red-alpha order");
    const auto rgba = texelFormat(VK_FORMAT_R8G8B8A8_UNORM, mako::backend::FrameEncoding::Sdr8);
    expect(rgba && packed(*rgba, 0x0f1720) == 0xff20170f,
        "RGBA stores nonlinear bytes in red-green-blue-alpha order");
    const auto sdr10 = texelFormat(VK_FORMAT_A2B10G10R10_UNORM_PACK32,
        mako::backend::FrameEncoding::SdrHighPrecision);
    expect(sdr10 && packed(*sdr10, 0xffffff) == 0xffffffff &&
            packed(*sdr10, 0xff0000) == (0xC0000000U | 1023U),
        "10-bit SDR keeps sRGB code values with red in the low bits");
    const auto argb10 = texelFormat(VK_FORMAT_A2R10G10B10_UNORM_PACK32,
        mako::backend::FrameEncoding::SdrHighPrecision);
    expect(argb10 && packed(*argb10, 0xff0000) == (0xC0000000U | (1023U << 20)),
        "A2R10G10B10 places red in the high colour bits");
    const auto hdr10 = texelFormat(VK_FORMAT_A2B10G10R10_UNORM_PACK32,
        mako::backend::FrameEncoding::Hdr10PqPacked);
    expect(hdr10 && hdr10->transfer == TexelFormat::Transfer::Pq, "HDR10 selects PQ");
    const auto white = packed(*hdr10, 0xffffff);
    const auto red = white & 0x3FF;
    // ST 2084 at 203 nits is about 0.58 of the code range.
    expect(red >= 585 && red <= 600 && ((white >> 10) & 0x3FF) == red && ((white >> 20) & 0x3FF) == red,
        "HDR10 white sits at the SDR reference level, not peak brightness");
    const auto scrgb = texelFormat(VK_FORMAT_R16G16B16A16_SFLOAT,
        mako::backend::FrameEncoding::ScRgbLinear);
    expect(scrgb && scrgb->bytesPerTexel == 8, "scRGB uses 8-byte texels");
    const auto linear = packed(*scrgb, 0xffffff);
    expect(std::abs(halfToFloat(static_cast<uint16_t>(linear & 0xFFFF)) - 203.0F / 80.0F) < 0.01F &&
            halfToFloat(static_cast<uint16_t>(linear >> 48)) == 1.0F,
        "scRGB white is reference white at 80 nits per unit with opaque alpha");
    expect(halfToFloat(static_cast<uint16_t>(packed(*scrgb, 0x808080) & 0xFFFF)) <
            halfToFloat(static_cast<uint16_t>(linear & 0xFFFF)) / 4.0F,
        "scRGB values are linearized before scaling");
}

void testPlacement() {
    using Position = ls::OverlayPosition;
    const VkExtent2D panel{376, 300};
    struct Anchor {
        Position position;
        int32_t x;
        int32_t y;
    };
    // Odd differences cover rounding on both centred axes.
    for (const auto& anchor : {
            Anchor{Position::TopLeft, 0, 0}, {Position::TopCenter, 452, 0}, {Position::TopRight, 905, 0},
            {Position::Center, 452, 250}, {Position::BottomLeft, 0, 501},
            {Position::BottomCenter, 452, 501}, {Position::BottomRight, 905, 501}}) {
        const auto placed = panelPlacement(anchor.position, {1281, 801}, panel);
        expect(placed.offset.x == anchor.x && placed.offset.y == anchor.y &&
                placed.extent.width == panel.width && placed.extent.height == panel.height,
            "each rectangle anchor touches its selected edges or centres on the selected axes");
        for (const VkExtent2D image : {VkExtent2D{320, 200}, panel, {1, 1}, {0, 0}}) {
            const auto clipped = panelPlacement(anchor.position, image, panel);
            expect(clipped.offset.x == 0 && clipped.offset.y == 0 &&
                    clipped.extent.width == image.width && clipped.extent.height == image.height,
                "a rectangle covering the whole image starts at the origin");
        }
    }
    const auto narrow = panelPlacement(Position::BottomRight, {320, 800}, panel);
    const auto shortWindow = panelPlacement(Position::TopCenter, {380, 200}, panel);
    expect(narrow.offset.x == 0 && narrow.extent.width == 320 &&
            narrow.offset.y == 500 && narrow.extent.height == 300 &&
            shortWindow.offset.x == 2 && shortWindow.extent.width == 376 &&
            shortWindow.offset.y == 0 && shortWindow.extent.height == 200,
        "clipping one axis preserves the anchor on the other");
}

size_t faceIndex(const uint8_t pixels) {
    for (size_t index = 0; index < overlay_font::faces.size(); ++index)
        if (overlay_font::faces[index].pixelSize == pixels)
            return index;
    expect(false, "the embedded font provides the requested size");
    return 0;
}

uint8_t facePixels(const VkExtent2D extent, const ls::OverlaySize size) {
    return overlay_font::faces[faceForExtent(extent, size)].pixelSize;
}

void testFaces() {
    expect(overlay_font::faces.size() == 8 && overlay_font::faces.front().pixelSize == 7 &&
            overlay_font::faces.back().pixelSize == 32,
        "the embedded font provides its eight sizes");
    for (size_t index = 1; index < overlay_font::faces.size(); ++index)
        expect(overlay_font::faces[index - 1].pixelSize < overlay_font::faces[index].pixelSize,
            "faces are stored in ascending size");
    const auto large = ls::OverlaySize::Large;
    const auto medium = ls::OverlaySize::Medium;
    const auto small = ls::OverlaySize::Small;
    // Large keeps the original panel at every height.
    expect(facePixels({1280, 800}, large) == 14 && facePixels({640, 400}, large) == 14 &&
            facePixels({1280, 720}, large) == 14,
        "Steam Deck and smaller windows use 14 px Large text");
    expect(facePixels({1920, 1080}, large) == 19 && facePixels({1920, 1200}, large) == 19 &&
            facePixels({2560, 1440}, large) == 24 && facePixels({2560, 1600}, large) == 24 &&
            facePixels({3840, 2160}, large) == 32,
        "larger outputs scale Large text with height");
    // Medium and Small sit about 25% and 50% below Large.
    expect(facePixels({1280, 800}, medium) == 10 && facePixels({1920, 1080}, medium) == 14 &&
            facePixels({2560, 1440}, medium) == 19 && facePixels({3840, 2160}, medium) == 24,
        "Medium text is about 25% smaller than Large");
    expect(facePixels({1280, 800}, small) == 7 && facePixels({1920, 1080}, small) == 10 &&
            facePixels({2560, 1440}, small) == 12 && facePixels({3840, 2160}, small) == 16,
        "Small text is about 50% smaller than Large");
    const std::vector<Line> lines{Line{Line::Kind::Header, "MAKO", {}},
        Line{Line::Kind::Text, "FPS", {}}, Line{Line::Kind::Graph, {}, {}}};
    const auto face14 = faceIndex(14);
    const auto geometry = panelGeometry(face14, lines);
    expect(geometry.padding == 12 && geometry.width == columns * 8 + 24,
        "14 px panels match the Decky editor's 12 px padding");
    const auto smallGeometry = panelGeometry(faceIndex(7), lines);
    expect(smallGeometry.width * 2 <= geometry.width + 8 && smallGeometry.height * 2 <= geometry.height + 8,
        "a 7 px panel is about half the size of a 14 px panel");
    const auto canvas = renderPanel(geometry, face14, lines, std::vector<float>(columns * 8 - 2, 16.7F));
    expect(canvas.width() == geometry.width && canvas.height() == geometry.height,
        "the raster matches the computed geometry");
    for (uint32_t x = 0; x < geometry.width; ++x)
        expect(canvas.pixel(x, 0) == 0x0f1720 && canvas.pixel(x, geometry.height - 1) == 0x0f1720,
            "the panel has no top or bottom border");
    for (uint32_t y = 0; y < geometry.height; ++y)
        expect(canvas.pixel(0, y) == 0x0f1720 && canvas.pixel(geometry.width - 1, y) == 0x0f1720,
            "the panel has no side border");
}

void testCanvasText() {
    expect(utf8Length("120 × 2 → …") == 11, "UTF-8 length counts code points");
    const auto face14 = faceIndex(14);
    Canvas canvas(64, 20, 0x000000);
    expect(canvas.text(face14, 0, 0, "A°?", 0xffffff, 8) == 3, "text reports the cells written");
    uint32_t bright = 0;
    for (uint32_t y = 0; y < 20; ++y)
        for (uint32_t x = 0; x < 8; ++x)
            bright = std::max(bright, canvas.pixel(x, y) & 0xFF);
    expect(bright == 0xFF, "glyph coverage reaches the text colour");
    Canvas outside(1, 1, 0x204060);
    outside.text(face14, -100, -100, "A", 0xffffff, 1);
    expect(outside.pixel(0, 0) == 0x204060, "text outside the canvas leaves its pixels alone");
    Canvas unknown(16, 20, 0x000000);
    Canvas question(16, 20, 0x000000);
    unknown.text(face14, 0, 0, "中", 0xffffff, 1);
    question.text(face14, 0, 0, "?", 0xffffff, 1);
    expect(std::equal(unknown.pixels().begin(), unknown.pixels().end(), question.pixels().begin()),
        "unsupported code points draw a question mark");
    Canvas limited(64, 20, 0x000000);
    expect(limited.text(face14, 0, 0, "ABCDEFGH", 0xffffff, 2) == 2, "text honours its cell budget");
}

void testHorizontalBar() {
    const auto face = faceIndex(14);
    const auto style = ls::OverlayStyle::Bar;
    Metrics metrics;
    metrics.outputFps = 60;
    metrics.realFps = metrics.generatedFps = 30;
    metrics.realFrameMs = 33.3;
    metrics.gpuBusyPercent = 99;
    metrics.cpuPercent = 4;
    metrics.vramUsedBytes = 1ULL << 30;
    const auto lines = overlayLines(activeStatus(), metrics, style);
    expect(contains(lines, "MAKO FG|2×") && contains(lines, "Flow|80%") &&
            contains(lines, "30 real") && contains(lines, "30 gen"),
        "bar includes generation, flow and the delivered FPS breakdown");
    auto lowered = activeStatus();
    lowered.appliedFlowScale = 0.8F * 2.0F / 3.0F;
    expect(contains(overlayLines(lowered, metrics, style), "Flow|80% > 53%"),
        "the bar shows the profile and applied Flow Scale when they differ");
    const auto bar = panelGeometry(face, lines, style, 1280);
    expect(bar.height == 25 && bar.width == 1280 && bar.graphWidth == 112,
        "Large reserves 14 text cells for the graph in a single 25 px row");
    const auto hasColour = [](const Canvas& canvas, const uint32_t colour) {
        return std::find(canvas.pixels().begin(), canvas.pixels().end(), colour) != canvas.pixels().end();
    };
    for (const uint32_t width : {1280U, 280U, 128U}) {
        const auto geometry = panelGeometry(face, lines, style, width);
        expect(geometry.width == width && geometry.height == bar.height,
            "dense and narrow bars keep the same single row");
        const auto canvas = renderPanel(geometry, face, lines, std::vector<float>(geometry.graphSamples(), 16.7F));
        expect(hasColour(canvas, 0xf2f5f8) && hasColour(canvas, 0x14507f),
            "FPS and the inline graph fit even on a narrow bar");
        expect(hasColour(canvas, 0xffbdad) == (width == 1280) &&
                hasColour(canvas, 0xc6b5fb) == (width == 1280),
            "the full bar shows GPU load warnings and memory, narrow bars omit fields without room");
    }
    const auto few = overlayLines({}, {}, style);
    expect(contains(few, "FG|off") && !find(few, "Flow") && !find(few, "GPU") &&
            panelGeometry(face, few, style, bar.width).height == bar.height,
        "idle and unavailable readings leave the bar height steady");
    metrics.gpuTemperatureMc = 81'000;
    metrics.gpuPowerUw = 26'000'000;
    metrics.realMaxMs = 70;
    auto adaptive = activeStatus();
    adaptive.adaptive = true;
    adaptive.adaptiveSteady = false;
    adaptive.targetFps = 120;
    adaptive.adaptiveActivity = OverlayAdaptiveActivity::Measuring;
    adaptive.scalingActive = true;
    adaptive.scalingFactor = 1.5;
    metrics.skippedFps = 2;
    metrics.outputFrameMs = 16.7;
    metrics.shadersRequested = metrics.shadersLoaded = true;
    metrics.shaderLabels = {"CAS", "Deband"};
    metrics.busiestCorePercent = 94;
    metrics.gpuFrequencyHz = 1'600'000'000;
    const auto full = overlayLines(adaptive, metrics, style);
    expect(contains(full, "81°C") && contains(full, "26 W") && contains(full, "Display|90 Hz") &&
            contains(full, "70.0 ms") && !find(few, "GPU temp") && !find(few, "3s max"),
        "secondary readings use available measurements");
    expect(contains(full, "MAKO FG|Adaptive Fractional") && contains(full, "Shaders|CAS, Deband") &&
            contains(full, "Target|120 FPS") && contains(full, "Delivery|2.0×") && contains(full, "State|measuring") &&
            contains(full, "Out|16.7 ms") && contains(full, "Busiest core|") && contains(full, "GPU clock|1600 MHz"),
        "the bar reports the running policy, effects, actual delivery and system readings");
    const std::vector<std::string_view> readingOrder{"FPS", "split", "graph", "Frame", "Out", "3s max",
        "MAKO FG", "Target", "Flow", "Delivery", "Skipped", "State", "Scale", "Shaders", "GPU", "GPU clock",
        "GPU temp", "GPU power", "VRAM", "CPU", "Busiest core", "Display"};
    for (const uint32_t width : {320U, 640U, 1280U, 1920U, 3400U}) {
        const auto geometry = panelGeometry(face, full, style, width);
        const auto inset = geometry.barFields.front().x;
        expect(inset >= std::min(24U, width / 16) && inset >= width / 50, "text has breathing room on both TVs and small screens");
        uint32_t end = 0;
        auto next = readingOrder.begin();
        auto previous = BarGroup::Frames;
        expect(geometry.height == 25 && geometry.graphWidth == std::min(112U, width / 8),
            "the graph has a fixed text-cell limit and takes at most one eighth of a narrow bar");
        for (const auto& placed : geometry.barFields) {
            const auto& line = full[placed.line];
            const std::string_view label = line.kind == Line::Kind::Graph ? "graph" : line.label.empty() ? "split" : std::string_view{line.label};
            next = std::find(next, readingOrder.end(), label);
            expect(next != readingOrder.end(), "visible readings follow rectangle order at every width");
            ++next;
            if (end != 0)
                expect(line.barGroup == previous ? placed.x == end + 8 : placed.x >= end + 16,
                    "related readings sit closer together than different groups");
            previous = line.barGroup;
            size_t cells = line.label.empty() ? 0 : utf8Length(line.label) + 1;
            for (const auto& run : line.runs)
                cells += utf8Length(run.text);
            if (placed.compact)
                cells = utf8Length(line.compactText);
            expect(placed.x >= end && placed.width == (line.kind == Line::Kind::Graph ?
                    geometry.graphWidth : cells * 8), "fitted fields have room for every glyph");
            end = placed.x + placed.width;
        }
        expect(end + inset == width, "the last reading leaves the same padding as the first");
        if (width == 320)
            expect(geometry.barFields.size() >= 4 && geometry.barFields[2].compact &&
                    full[geometry.barFields[2].line].compactText == "Fractional" && geometry.barFields[3].compact &&
                    full[geometry.barFields[3].line].compactText == "FX 2 on",
                "a 320 px window keeps FPS, graph, Adaptive policy and shader status");
        if (width == 3400)
            expect(geometry.barFields.size() == readingOrder.size(), "wide bars show every group and all available readings");
    }
    adaptive.adaptiveSteady = true;
    metrics.shaderLabels = {"CAS", "Deband", "An unusually long effect name", "Clarity"};
    const auto steady = overlayLines(adaptive, metrics, style);
    expect(contains(steady, "MAKO FG|Adaptive Steady") && contains(steady, "Shaders|CAS, Deband +2"),
        "the bar distinguishes Steady and reports how many active effects were omitted");
    metrics.shaderLabels = {std::string(19, 'A') + "éééééééé", "CAS"};
    const auto longShader = overlayLines(adaptive, metrics, style);
    expect(contains(longShader, std::string(19, 'A') + "é… +1"),
        "a long effect name is shortened on a glyph boundary and keeps the remaining count");
    metrics.shadersLoaded = false;
    expect(contains(overlayLines(adaptive, metrics, style), "Shaders|unloaded") && contains(few, "Shaders|off"),
        "requested but unloaded shaders are distinct from disabled shaders");
    const auto sparse = panelGeometry(face, few, style, 3400);
    expect(sparse.graphWidth == 112 && sparse.graphSamples() == 110,
        "an ultrawide output with sparse readings still draws a compact graph");
    std::vector<float> samples(sparse.graphSamples(), 16.7F);
    samples.back() = 80.0F;
    const auto expanded = renderPanel(sparse, face, few, samples);
    const uint32_t graphRight = sparse.barFields[1].x + sparse.graphWidth - 1;
    expect(expanded.pixel(graphRight - 1, sparse.padding + 2) == 0xffbdad &&
            expanded.pixel(graphRight, sparse.padding + 2) == 0x465666,
        "the newest hitch reaches the last interior pixel on an ultrawide graph");
    const auto& last = sparse.barFields.back();
    const uint32_t rightInset = last.x + last.width;
    bool lastGlyphVisible = false;
    for (uint32_t y = sparse.padding; y < sparse.height - sparse.padding; ++y)
        for (uint32_t x = rightInset - 8; x < rightInset; ++x)
            lastGlyphVisible |= expanded.pixel(x, y) != 0x0f1720;
    for (uint32_t y = 0; y < sparse.height; ++y)
        for (uint32_t x = 0; x < sparse.barFields.front().x; ++x)
            expect(expanded.pixel(x, y) == 0x0f1720 && expanded.pixel(sparse.width - 1 - x, y) == 0x0f1720,
                "only the bar background is drawn in either end padding, with no border");
    for (uint32_t x = 0; x < sparse.width; ++x)
        expect(expanded.pixel(x, 0) == 0x0f1720 && expanded.pixel(x, sparse.height - 1) == 0x0f1720,
            "the bar has no top or bottom border");
    expect(lastGlyphVisible, "the final glyph fits in full before the right padding");
    for (const uint32_t width : {0U, 1U, 7U}) {
        const auto tiny = panelGeometry(faceIndex(7), lines, style, width);
        expect(renderPanel(tiny, faceIndex(7), lines, {}).width() == width,
            "a window narrower than one field keeps the raster inside its bounds");
    }
    for (const VkExtent2D image : {VkExtent2D{1921, 1081}, {1280, 800}, {320, 200}, {8, 8}, {1, 1}, {0, 0}}) {
        for (const auto size : {ls::OverlaySize::Small, ls::OverlaySize::Medium, ls::OverlaySize::Large}) {
            const auto geometry = panelGeometry(faceForExtent(image, size), full, style, image.width);
            const VkExtent2D raster{geometry.width, geometry.height};
            const auto top = barPlacement(ls::OverlayBarPosition::Top, image, raster);
            const auto bottom = barPlacement(ls::OverlayBarPosition::Bottom, image, raster);
            const auto visibleHeight = std::min(raster.height, image.height);
            expect(top.offset.x == 0 && bottom.offset.x == 0 && top.offset.y == 0 &&
                    bottom.offset.y == static_cast<int32_t>(image.height - visibleHeight) &&
                    top.extent.width == image.width && bottom.extent.width == image.width &&
                    top.extent.height == visibleHeight && bottom.extent.height == visibleHeight,
                "both bars fill the exact image width and touch the selected edge at every font size");
        }
    }
}

void testFpsOnly() {
    const auto style = ls::OverlayStyle::FpsOnly;
    const VkExtent2D image{1280, 800};
    Metrics metrics;
    metrics.realFps = metrics.generatedFps = 60;
    metrics.shadersLoaded = true;
    metrics.shaderLabels = {"CAS"};
    uint32_t previousHeight = 0;
    for (const auto size : {ls::OverlaySize::Small, ls::OverlaySize::Medium, ls::OverlaySize::Large}) {
        const auto face = faceForExtent(image, size);
        const auto& font = mako::layer::overlay_font::faces[face];
        for (const auto fps : {0, 9, 60, 120, 1000}) {
            metrics.outputFps = fps + 0.25;
            const auto lines = overlayLines(activeStatus(), metrics, style);
            const auto digits = std::to_string(fps);
            expect(lines.size() == 1 && lines[0].label == digits && lines[0].runs.empty(),
                "FPS only shows the rounded output rate, including generated frames, as a bare number");
            const auto panel = panelGeometry(face, lines, style, image.width);
            expect(panel.graphSamples() == 0 && panel.width == (std::max<size_t>(3, digits.size()) + 2) * font.advance &&
                    panel.height == font.lineHeight + 2 * panel.padding && panel.padding > 0,
                "counter has stable padded bounds for one to three digits and fits larger rates");
            const auto raster = renderPanel(panel, face, lines, {});
            Canvas expected(panel.width, panel.height, 0x0f1720);
            expected.text(face, static_cast<int32_t>((panel.width - digits.size() * font.advance) / 2),
                static_cast<int32_t>(panel.padding), digits, 0xf2f5f8, digits.size());
            for (uint32_t y = 0; y < panel.height; ++y)
                for (uint32_t x = 0; x < panel.width; ++x)
                    expect(raster.pixel(x, y) == expected.pixel(x, y),
                        "only the centred FPS digits are drawn, with no border");
        }
        const auto height = panelGeometry(face, overlayLines(activeStatus(), metrics, style), style, image.width).height;
        expect(height > previousHeight, "all three counter sizes scale with the selected face");
        previousHeight = height;
    }
}

void testPanelColours() {
    const auto face = faceIndex(14);
    const std::vector<Line> lines{Line{Line::Kind::Header, "MAKO", {}},
        Line{Line::Kind::Text, "FPS", {{"120", Tone::Value}}},
        Line{Line::Kind::Text, "Flow", {{"1.00", Tone::Accent}}}, Line{Line::Kind::Graph, {}, {}}};
    std::vector<float> graph(columns * 8 - 2, 16.7F);
    graph[10] = 80.0F;
    const auto panel = renderPanel(panelGeometry(face, lines), face, lines, graph);
    for (const uint32_t colour : {0x0f1720U, 0xf2f5f8U, 0x14507fU, 0xffbdadU})
        expect(std::find(panel.pixels().begin(), panel.pixels().end(), colour) != panel.pixels().end(),
            "the completed panel contains the background, FPS text, graph bars and a hitch");
}

void testFrameStatistics() {
    std::vector<uint64_t> real;
    std::vector<uint64_t> output;
    const uint64_t frame = 16'666'667;
    uint64_t time = 1'000'000'000;
    for (int index = 0; index < 180; ++index) {
        real.push_back(time & ~uint64_t{1});
        output.push_back(time & ~uint64_t{1});
        output.push_back(((time + frame / 2) & ~uint64_t{1}) | 1);
        time += index == 60 ? frame * 3 : frame;
    }
    const uint64_t now = time;
    // Fixed 3× would ask for two generated frames per real frame; record a
    // one-frame shortfall on ten frames of the last second.
    std::vector<uint64_t> skipped;
    for (uint64_t index = 0; index < 10; ++index)
        skipped.push_back(skippedEvent(now - 900'000'000 + index * frame * 5, 1));
    skipped.push_back(skippedEvent(now - 2'000'000'000, 200));
    expect((skippedEvent(now, 300) & 0xFF) == 0xFF, "a skipped event saturates its count");
    const auto window = frameWindow(real, output, skipped, now, 1'000'000'000);
    expect(std::abs(window.skippedFps - 10.0) < 1.0,
        "skipped generated frames are rated over the trailing second only");
    expect(std::abs(window.realFps - 60.0) < 2.5 && std::abs(window.outputFps - 120.0) < 5.0 &&
            std::abs(window.generatedFps - 60.0) < 2.5,
        "real, output and generated rates come from the trailing second");
    expect(window.realFrameMs && *window.realFrameMs > 16.0 && *window.realFrameMs < 18.5,
        "the average real frame time follows the cadence");
    const auto longWindow = frameWindow(real, output, {}, now, 3'000'000'000);
    expect(longWindow.realMaxMs && std::abs(*longWindow.realMaxMs - 50.0) < 0.5,
        "the longest real interval reports a hitch");
    // A freshly enabled overlay has only half a second of history.
    std::vector<uint64_t> young;
    for (uint64_t index = 0; index < 30; ++index)
        young.push_back((now - 500'000'000 + index * frame) & ~uint64_t{1});
    const auto fresh = frameWindow(young, young, {}, now, 1'000'000'000);
    expect(std::abs(fresh.realFps - 60.0) < 3.0 && std::abs(fresh.outputFps - 60.0) < 3.0,
        "a young history reports its rate over the time it covers");
    const auto graph = frameGraph(real, now, 3'000'000'000, 300);
    const auto peak = *std::max_element(graph.begin(), graph.end());
    expect(std::abs(peak - 50.0F) < 0.5F, "the graph marks the hitch");
    expect(std::count_if(graph.begin(), graph.end(), [](float value) { return value > 40.0F; }) >= 4,
        "a long frame spans the columns it covers");
    expect(frameGraph({}, now, 3'000'000'000, 10) == std::vector<float>(10, 0.0F),
        "no frames leave the graph empty");

    OverlayFrameHistory history;
    for (uint64_t value = 1; value <= OverlayFrameHistory::capacity + 10; ++value)
        history.push(value * 2);
    std::vector<uint64_t> copy;
    history.snapshot(copy);
    expect(!copy.empty() && copy.back() == (OverlayFrameHistory::capacity + 10) * 2 &&
            std::is_sorted(copy.begin(), copy.end()) && copy.size() < OverlayFrameHistory::capacity,
        "history snapshots keep the newest entries in order with writer slack");
    history.clear();
    history.push(42);
    history.snapshot(copy);
    expect(copy == std::vector<uint64_t>{42}, "a cleared history forgets frames from before Off");
}

void testLines() {
    Metrics metrics;
    metrics.outputFps = 120;
    metrics.realFps = 60;
    metrics.generatedFps = 60;
    metrics.realFrameMs = 16.7;
    metrics.outputFrameMs = 8.3;
    metrics.realMaxMs = 40.0;
    metrics.gpuBusyPercent = 98;
    metrics.gpuFrequencyHz = 1'600'000'000;
    metrics.gpuTemperatureMc = 62'000;
    metrics.gpuPowerUw = 14'200'000;
    metrics.vramUsedBytes = 1ULL << 29;
    metrics.vramTotalBytes = 1ULL << 30;
    metrics.gttUsedBytes = 3ULL << 30;
    metrics.gttTotalBytes = 6ULL << 30;
    metrics.cpuPercent = 35.0;
    metrics.busiestCorePercent = 97.0;
    metrics.shadersRequested = true;
    metrics.shadersLoaded = true;
    metrics.shaderLabels = {"CAS", "HDR Look (SDR)"};
    auto status = activeStatus();
    auto lines = overlayLines(status, metrics);
    expect(lines.front().kind == Line::Kind::Header && lines.front().runs.front().text == "Default",
        "the header names the profile");
    expect(contains(lines, "FPS|120  60 real + 60 generated"), "FPS splits real and generated frames");
    expect(std::count_if(lines.begin(), lines.end(), [](const Line& line) {
            return line.kind == Line::Kind::Graph; }) == 1, "one frame graph row");
    expect(contains(lines, "16.7 ms real · 8.3 out · max 40.0"), "frame times include the maximum");
    const auto* frame = find(lines, "Timing");
    expect(frame && frame->runs.back().tone == Tone::Warning, "a long maximum is highlighted");
    expect(contains(lines, "Frame Gen|MAKO FG · Balanced") &&
            contains(lines, "|Fixed 2× · Flow 80%"),
        "Frame Generation lists model, mode, multiplier and Flow Scale");
    expect(!contains(lines, "Flow 80% >"), "an unchanged Flow Scale shows one value");
    auto lowered = status;
    lowered.appliedFlowScale = 0.8F * 2.0F / 3.0F;
    expect(contains(overlayLines(lowered, metrics), "|Fixed 2× · Flow 80% > 53%"),
        "a Flow Scale lowered by MAKO FG's resolution rule shows both values");
    auto partitioned = status;
    partitioned.multiplier = 3;
    partitioned.refreshHz = 120;
    partitioned.partitionedRealFps = 50;
    partitioned.liveCapFps = 50;
    partitioned.liveCapSource = OverlayCapSource::Partitioned;
    const auto partitionedLines = overlayLines(partitioned, metrics);
    expect(contains(partitionedLines, "|Partitioned 50 · 2.4× · Flow 80%") &&
            contains(partitionedLines, "Real cap|50 FPS") && !contains(partitionedLines, "50 FPS · Partitioned") &&
            contains(partitionedLines, "Delivery|2.0× now") && !contains(partitionedLines, "3×"),
        "Partitioned shows the expected split separately from measured delivery");
    const auto bar = overlayLines(partitioned, metrics, ls::OverlayStyle::Bar);
    const auto* generation = find(bar, "MAKO FG");
    expect(generation && joined(*generation) == "MAKO FG|Partitioned 50 · 2.4×" &&
            generation->compactText == "FG 2.4×" && contains(bar, "Delivery|2.0×"),
        "the full and compact bars keep the Partitioned factor");
    auto limited = partitioned;
    limited.partitionedRealFps = 40;
    limited.liveCapFps = 40;
    limited.partitionedOutputLimitFps = 60;
    const auto limitedLines = overlayLines(limited, metrics);
    expect(contains(limitedLines, "|Partitioned 40 · 1.5× · Flow 80%") && contains(limitedLines, "60 FPS limit") &&
            contains(limitedLines, "Display|120 Hz") && contains(limitedLines, "Real cap|40 FPS"),
        "a lower Steam limit changes the split while the panel refresh stays visible");
    limited.partitionedOutputLimitFps = 90;
    limited.appliedFlowScale = lowered.appliedFlowScale;
    const auto longSplit = overlayLines(limited, metrics);
    expect(contains(longSplit, "|Partitioned 40 · 2.3×") &&
            contains(longSplit, "|90 FPS limit · Flow 80% > 53%"),
        "half-tenths round like the editor and a long Flow Scale fits beside the limit");
    limited.appliedFlowScale.reset();
    limited.partitionedOutputLimitFps = 30;
    expect(contains(overlayLines(limited, metrics), "|Partitioned 30 · 1× ·"),
        "real frames alone can fill the output limit");
    auto split = partitioned;
    split.partitionedRealFps = 61;
    expect(contains(overlayLines(split, metrics), "|Partitioned 61 · 1.97× ·"),
        "a split next to an integer stays distinct from that integer");
    split.partitionedRealFps = 20;
    expect(contains(overlayLines(split, metrics), "|Partitioned 20 · 3× ·"),
        "the saved ceiling bounds a split that cannot fill the display");
    split.refreshHz.reset();
    expect(contains(overlayLines(split, metrics), "|Partitioned 20 · ≤3× ·"),
        "without a known output rate only the ceiling is available");
    partitioned.partitionedRealFps = 45;
    partitioned.liveCapFps = 45;
    partitioned.liveCapSource = OverlayCapSource::BaseFpsCap;
    const auto capped = overlayLines(partitioned, metrics);
    expect(contains(capped, "Real cap|45 FPS · Real FPS Limit") && contains(capped, "|Partitioned 45 · 2.7×"),
        "a lower Real FPS Limit sets the split and keeps its name on Partitioned's cap");
    expect(contains(lines, "Delivery|2.0× now") && !contains(lines, "skipped"),
        "Fixed delivery reports the live ratio without a shortfall");
    expect(contains(lines, "Shaders|CAS · HDR Look (SDR)"), "active shaders use Decky's names in order");
    const auto* gpu = find(lines, "GPU");
    expect(gpu && joined(*gpu) == "GPU|98% · 1600 MHz · 62°C · 14.2 W" &&
            gpu->runs.front().tone == Tone::Warning,
        "GPU telemetry is listed and saturation is highlighted");
    expect(contains(lines, "Memory|VRAM 0.5/1.0 · GTT 3.0/6.0 GiB"),
        "integrated GPUs show both dedicated and shared GPU memory");
    const auto* cpu = find(lines, "CPU");
    expect(cpu && joined(*cpu) == "CPU|35% · busiest core 97%" && cpu->runs.back().tone == Tone::Warning,
        "a saturated core is visible behind a low average");
    expect(contains(lines, "Display|90 Hz · FIFO · SDR"), "display facts are listed");
    expect(!find(lines, "Real cap") && !find(lines, "Headroom") && !find(lines, "Note"),
        "caps and notes stay hidden while unused");

    // Fixed with a shortfall, a live cap and Cadence Recovery.
    metrics.outputFps = 110;
    metrics.generatedFps = 50;
    metrics.skippedFps = 10;
    status.multiplier = 2;
    status.cadenceRecovery = true;
    status.liveCapFps = 60;
    status.liveCapSource = OverlayCapSource::BaseFpsCap;
    lines = overlayLines(status, metrics);
    const auto* delivery = find(lines, "Delivery");
    expect(delivery && joined(*delivery) == "Delivery|1.8× now · 10 skipped" &&
            delivery->runs.back().tone == Tone::Warning,
        "skipped generated frames are counted and highlighted");
    expect(contains(lines, "|Cadence Recovery"), "Cadence Recovery is named under the policy");
    status.antiLag = "Anti-Lag";
    lines = overlayLines(status, metrics);
    expect(contains(lines, "|Cadence Recovery · Anti-Lag"), "Anti-Lag joins the policy options");
    status.antiLag = "Anti-Lag (queue cap only)";
    lines = overlayLines(status, metrics);
    const auto row = [&](const std::string_view text) {
        return std::any_of(lines.begin(), lines.end(), [&](const Line& line) { return joined(line) == text; });
    };
    expect(row("|Cadence Recovery") && row("|Anti-Lag (queue cap only)") &&
            std::count_if(lines.begin(), lines.end(), [](const Line& line) {
                return joined(line).find("Anti-Lag") != std::string::npos;
            }) == 1,
        "a qualified Anti-Lag label too long for the options row takes its own row, once");
    status.antiLag.reset();
    using mako::layer::antiLagOverlayLabel;
    using Label = std::optional<std::string_view>;
    expect(antiLagOverlayLabel("1", true, true, true) == Label("Anti-Lag") &&
            antiLagOverlayLabel("1", true, true, false) == Label("Anti-Lag") &&
            antiLagOverlayLabel("1", false, false, true) == Label("Anti-Lag (no effect)") &&
            antiLagOverlayLabel(nullptr, false, false, true) == Label("Anti-Lag (no effect)") &&
            antiLagOverlayLabel(nullptr, true, true, true) == Label("Anti-Lag (not applied)") &&
            antiLagOverlayLabel("0", true, false, true) == Label("Anti-Lag (not applied)") &&
            !antiLagOverlayLabel("0", true, true, false) &&
            !antiLagOverlayLabel(nullptr, true, true, false),
        "Anti-Lag shows what the launch applied, and a profile request it could not apply");
    expect(antiLagOverlayLabel("1", true, false, true) == Label("Anti-Lag (queue cap only)") &&
            antiLagOverlayLabel("1", true, false, false) == Label("Anti-Lag (queue cap only)"),
        "Anti-Lag without DXVK's latency sleep says it only caps the game's queue");
    {
        using mako::layer::dxvkHasLatencySleep;
        using mako::layer::dxvkVersionName;
        const auto dxvk = [](const std::uint32_t major, const std::uint32_t minor,
                const std::uint32_t patch) {
            return (major << 22U) | (minor << 12U) | patch;
        };
        expect(!dxvkHasLatencySleep(dxvk(2, 5, 0)) && dxvkHasLatencySleep(dxvk(2, 6, 0)) &&
                dxvkHasLatencySleep(dxvk(2, 7, 1)) && dxvkHasLatencySleep(dxvk(3, 0, 0)) &&
                dxvkHasLatencySleep(dxvk(3, 1, 0)) && !dxvkHasLatencySleep(dxvk(3, 2, 0)) &&
                !dxvkHasLatencySleep(dxvk(3, 2, 1)) && !dxvkHasLatencySleep(dxvk(4, 0, 0)) &&
                !dxvkHasLatencySleep(0),
            "DXVK has its latency sleep from 2.6 until 3.2 removed it");
        expect(dxvkVersionName(dxvk(3, 2, 1)) == "3.2.1" && dxvkVersionName(0) == "none",
            "the runtime state names the DXVK version");
        using mako::layer::antiLagLatencySleepEngine;
        expect(antiLagLatencySleepEngine("DXVK", dxvk(3, 1, 0)) &&
                !antiLagLatencySleepEngine("DXVK", dxvk(3, 2, 0)) &&
                !antiLagLatencySleepEngine("vkd3d", dxvk(3, 1, 0)) &&
                !antiLagLatencySleepEngine("mesa zink", dxvk(3, 1, 0)) &&
                !antiLagLatencySleepEngine("", 0),
            "only a swapchain DXVK presents gets DXVK's latency sleep, never VKD3D-Proton's");
        auto& version = mako::layer::antiLagDxvkVersion();
        mako::layer::noteAntiLagInstanceEngine("mesa zink", dxvk(9, 9, 9));
        expect(version.load() == 0, "other engines leave the DXVK version unset");
        mako::layer::noteAntiLagInstanceEngine("DXVK", dxvk(3, 2, 1));
        mako::layer::noteAntiLagInstanceEngine("vkd3d", dxvk(3, 0, 0));
        expect(version.load() == dxvk(3, 2, 1) && mako::layer::antiLagEngineSeen().load(),
            "the DXVK version survives a later VKD3D-Proton instance");
        version.store(0);
        mako::layer::antiLagEngineSeen().store(false);
    }
    expect(mako::layer::antiLagApplied("1", true) &&
            !mako::layer::antiLagApplied("1", false) &&
            !mako::layer::antiLagApplied("0", true) &&
            !mako::layer::antiLagApplied(nullptr, true),
        "Anti-Lag counts as applied only when the launch set it for DXVK or VKD3D-Proton");
    expect(contains(lines, "Real cap|60 FPS · Real FPS Limit"), "the live cap names its owner");

    // Fractional Adaptive with every option, Ultra and GPU Headroom limiting.
    metrics.outputFps = 120;
    metrics.generatedFps = 60;
    metrics.skippedFps = 0;
    status = activeStatus();
    status.adaptive = true;
    status.targetFps = 120;
    status.adaptiveMaxMultiplier = 3;
    status.ultraPerformance = true;
    status.smoothCadence = true;
    status.realFramePriority = ls::AdaptiveFractionalRealFramePriority::High;
    status.targetFollowsRefresh = true;
    status.adaptiveActivity = OverlayAdaptiveActivity::Testing;
    status.adaptiveCeiling = 3;
    status.liveCapFps = 52.5;
    status.liveCapSource = OverlayCapSource::GpuHeadroom;
    status.gpuHeadroomPercent = 10;
    status.gpuHeadroomLimiting = true;
    status.scalingEnabled = true;
    status.scalingActive = true;
    status.scalingMethod = ls::ScalingMethod::Mako;
    status.scalingFactor = 1.5;
    status.sourceExtent = {853, 533};
    status.scalingRequestedFactor = 2.0;
    status.scalingFallbackFrom = ls::ScalingMethod::Ls1;
    status.scalingFallbackReason = "ls1-shader-translation-failed";
    status.variableRefresh = true;
    status.encoding = mako::backend::FrameEncoding::Hdr10PqPacked;
    lines = overlayLines(status, metrics);
    expect(contains(lines, "Frame Gen|MAKO FG · Balanced · Ultra") &&
            contains(lines, "|Fractional > 120 · ≤3× · Flow 80%") &&
            contains(lines, "|Smooth Cadence · Priority High · Refresh target"),
        "Adaptive names its variant, target, ceiling and options");
    expect(contains(lines, "Delivery|2.0× now · testing 3×"), "Adaptive shows what it is doing now");
    const auto* limits = find(lines, "Real cap");
    expect(limits && joined(*limits) == "Real cap|52.5 FPS · GPU Headroom 10%" &&
            limits->runs.back().tone == Tone::Warning && !find(lines, "Headroom"),
        "a limiting GPU Headroom cap is named and highlighted once");
    expect(contains(lines, "Scaling|MAKO Scaler 1.50×") && contains(lines, "|853×533 > 1280×800") &&
            contains(lines, "|Limited from 2.00× by display") &&
            contains(lines, "|LS1 Quality failed · ls1 shader translation failed"),
        "scaling lists model, extents, a lowered factor and a fallback");
    expect(!contains(lines, "|SMAA off · hdr output"), "anti-aliasing stays silent when it was not saved");
    const auto antiAliasingNote = [&](const std::string_view text) -> std::optional<Tone> {
        for (const auto& line : overlayLines(status, metrics))
            if (joined(line) == text)
                return line.runs.back().tone;
        return std::nullopt;
    };
    status.scalingAntiAliasingInactiveReason = "hdr-output";
    expect(antiAliasingNote("|SMAA off · hdr output") == Tone::Muted,
        "HDR output names the anti-aliasing limit");
    status.scalingAntiAliasingInactiveReason = "setup-failed";
    expect(antiAliasingNote("|SMAA off · setup failed") == Tone::Warning,
        "an anti-aliasing failure is a warning");
    status.scalingAntiAliasingInactiveReason = "scaler-unavailable";
    expect(!contains(overlayLines(status, metrics), "SMAA off"),
        "a MAKO Scaler fallback is left to the scaling row");
    status.scalingAntiAliasingInactiveReason.clear();
    status.scalingAntiAliasing = true;
    expect(contains(overlayLines(status, metrics), "Scaling|MAKO Scaler 1.50× · SMAA"),
        "active anti-aliasing is named on the scaling row");
    status.scalingAntiAliasing = false;
    expect(contains(lines, "Display|90 Hz · VRR · FIFO · HDR10"), "VRR and HDR are reported");
    expect(std::none_of(lines.begin(), lines.end(), [](const Line& line) {
            return joined(line).find("→") != std::string::npos; }),
        "panel text uses > instead of arrows");
    status.adaptiveSteady = true;
    status.adaptiveActivity = OverlayAdaptiveActivity::Active;
    status.adaptiveCeiling = 2;
    status.liveCapSource = OverlayCapSource::Steady;
    lines = overlayLines(status, metrics);
    expect(contains(lines, "|Steady > 120 · ≤3× · Flow 80%") && contains(lines, "|Smooth Cadence · Refresh target") &&
            contains(lines, "Delivery|2.0× now · up to 2×") && contains(lines, "Real cap|52.5 FPS") &&
            !contains(lines, "52.5 FPS · Steady") && contains(lines, "Headroom|10% · not limiting"),
        "Steady hides Fractional-only priority, shows its own cap without repeating Steady and keeps Headroom visible");

    // Model fallback, pending restart and pending recreation notes.
    status = activeStatus();
    status.modelFallbackFrom = ls::FrameGenerationModel::LosslessScaling;
    status.recreationPending = true;
    lines = overlayLines(status, metrics);
    expect(contains(lines, "Note|LSFG 3.1 unavailable > MAKO FG") &&
            contains(lines, "Note|Changes wait for a resolution change"),
        "a model fallback and a pending recreation are explained");
    status.lsfgModel = ls::LsfgModel::Next;
    lines = overlayLines(status, metrics);
    expect(contains(lines, "Note|LSFG Next unavailable > MAKO FG"),
        "an LSFG Next fallback names the model that could not start");
    status.modelPending = ls::FrameGenerationModel::LosslessScaling;
    status.pendingLsfgModel = ls::LsfgModel::Lsfg31;
    lines = overlayLines(status, metrics);
    expect(contains(lines, "Note|LSFG Next unavailable > MAKO FG") &&
            contains(lines, "Note|LSFG 3.1 starts after a game restart"),
        "LSFG 3.1 chosen after an LSFG Next fallback waits for a restart");
    status = activeStatus();
    status.modelPending = ls::FrameGenerationModel::LosslessScaling;
    status.restartPending = true;
    lines = overlayLines(status, metrics);
    expect(contains(lines, "Note|LSFG 3.1 starts after a game restart") &&
            !contains(lines, "Some changes need a game restart"),
        "a pending model change is named instead of a generic restart note");
    status.modelPending.reset();
    expect(contains(overlayLines(status, metrics), "Note|Some changes need a game restart"),
        "other restart-bound changes get a generic note");

    // A multiplier the game's swapchain has no room for keeps the old one running; name the one that waits.
    status = activeStatus();
    status.multiplier = 4;
    status.recreationPending = true;
    status.pendingMultiplier = 5;
    lines = overlayLines(status, metrics);
    expect(contains(lines, "|Fixed 4×") && contains(lines, "Note|Fixed 5× starts after a game restart") &&
            !contains(lines, "Changes wait for a resolution change"),
        "a waiting Fixed multiplier is named beside the one that runs");
    status.pendingPartitionedRealFps = 35;
    expect(contains(overlayLines(status, metrics), "Note|Partitioned 35 · 5× starts after a game restart"),
        "a waiting Partitioned multiplier is named with its Real FPS, not as Fixed");
    status.pendingPartitionedRealFps = 0;
    status.pendingAdaptive = true;
    expect(contains(overlayLines(status, metrics), "Note|Adaptive ≤5× starts after a game restart"),
        "a waiting Adaptive ceiling is named in the policy row's terms");
    lines = overlayLines(status, metrics, ls::OverlayStyle::Bar);
    expect(contains(lines, "MAKO FG|4×") && contains(lines, "Pending|≤5× after restart"),
        "the bar keeps the running multiplier and adds the waiting one");
    status.pendingMultiplier.reset();
    expect(!find(overlayLines(status, metrics, ls::OverlayStyle::Bar), "Pending"),
        "nothing waits once the multiplier applies");

    status = activeStatus();
    status.model = ls::FrameGenerationModel::LosslessScaling;
    status.lighterModel = true;
    status.frameGenerationPaused = true;
    lines = overlayLines(status, Metrics{});
    expect(contains(lines, "Frame Gen|LSFG 3.1 · Performance model · paused") && !find(lines, "Delivery"),
        "a paused Lossless Scaling model is identified without a delivery row");
    {
        auto next = status;
        next.lsfgModel = ls::LsfgModel::Next;
        next.lighterModel = false;
        expect(contains(overlayLines(next, Metrics{}), "Frame Gen|LSFG Next · paused"),
            "LSFG Next is named without the LSFG 3.1 Performance variant");
    }
    expect(contains(lines, "FPS|0  real frames only") && contains(lines, "Timing|waiting for frames"),
        "an empty history waits for frames");
    expect(contains(lines, "GPU|Unavailable") && contains(lines, "Memory|Unavailable") &&
            contains(lines, "CPU|Unavailable") && contains(lines, "Shaders|Off"),
        "missing telemetry keeps its rows and says Unavailable");
    {
        // The panel keeps the same rows whether or not readings exist.
        Metrics full;
        full.realFps = 60;
        full.outputFps = 60;
        full.realFrameMs = 16.7;
        full.gpuBusyPercent = 50;
        full.vramUsedBytes = 1ULL << 30;
        full.vramTotalBytes = 4ULL << 30;
        full.cpuPercent = 20;
        const auto withReadings = overlayLines(status, full);
        const auto withoutReadings = overlayLines(status, Metrics{});
        expect(withReadings.size() == withoutReadings.size(),
            "missing readings do not add or remove panel rows");
        Metrics partial;
        partial.gpuTemperatureMc = 58'000;
        partial.cpuMeasuring = true;
        const auto partialLines = overlayLines(status, partial);
        expect(contains(partialLines, "GPU|58°C") && contains(partialLines, "CPU|Measuring") &&
                contains(partialLines, "Memory|Unavailable"),
            "partial readings show what exists and CPU says Measuring before its second sample");
        Metrics invalid;
        invalid.vramUsedBytes = 1ULL << 30;
        invalid.vramTotalBytes = 0;
        invalid.realFrameMs = std::numeric_limits<double>::quiet_NaN();
        invalid.outputFps = std::numeric_limits<double>::infinity();
        const auto invalidLines = overlayLines(status, invalid);
        expect(contains(invalidLines, "Memory|Unavailable") && !contains(invalidLines, "nan") &&
                !contains(invalidLines, "inf"),
            "a zero VRAM total or a non-finite rate never prints nonsense");
        const auto canvas = renderPanel(panelGeometry(faceIndex(7), invalidLines), faceIndex(7), invalidLines, std::vector<float>(columns * 4 - 2,
            std::numeric_limits<float>::quiet_NaN()));
        expect(canvas.width() > 0 && canvas.height() > 0, "a panel with invalid graph samples still renders");
    }
    status.frameGenerationEnabled = false;
    expect(contains(overlayLines(status, Metrics{}), "Frame Gen|Off"), "disabled Frame Generation reads Off");
    status.refreshHz.reset();
    expect(contains(overlayLines(status, Metrics{}), "Display|Desktop"), "no Gamescope means the desktop");
    status.gamescope = true;
    expect(contains(overlayLines(status, Metrics{}), "Display|Gamescope"),
        "Gamescope without refresh feedback is not reported as the desktop");
    status.frameGenerationProvisioned = false;
    expect(contains(overlayLines(status, Metrics{}), "Frame Gen|Off (not loaded at launch)"),
        "unprovisioned Frame Generation explains the restart boundary");
    status = activeStatus();
    status.frameGenerationUnavailable = "offscreen window";
    expect(contains(overlayLines(status, Metrics{}), "Frame Gen|Unavailable · offscreen window"),
        "unavailable Frame Generation names the cause");
    status.scalingEnabled = true;
    status.scalingInactiveReason = "variable-surface-memory-budget";
    expect(contains(overlayLines(status, Metrics{}), "Scaling|Inactive · variable surface memory budget"),
        "inactive scaling explains why in words");
    // A process-wide refusal says what to change: through MAKO's launchers only Gamescope WSI
    // Compatibility with HDR refuses scaling; without them, the launch itself does.
    status.scalingInactiveReason = "process-unsupported";
    expect(contains(overlayLines(status, Metrics{}), "Scaling|Inactive · turn off WSI or HDR"),
        "a MAKO launch refusing scaling names the two toggles");
    status.makoLaunch = false;
    expect(contains(overlayLines(status, Metrics{}), "Scaling|Inactive · use MAKO's launch option"),
        "a launch outside MAKO's launchers points to the launch option");
    for (const bool launched : {true, false}) {
        status.makoLaunch = launched;
        for (const auto& line : overlayLines(status, Metrics{}))
            if (line.label == "Scaling") {
                size_t cells = 0;
                for (const auto& run : line.runs)
                    cells += static_cast<size_t>(std::count_if(run.text.begin(), run.text.end(),
                        [](const char byte) { return (static_cast<unsigned char>(byte) & 0xC0U) != 0x80U; }));
                expect(cells <= columns - labelColumns, "the scaling reason fits its row");
            }
    }
    status = activeStatus();
    status.gpuHeadroomPercent = 15;
    expect(contains(overlayLines(status, Metrics{}), "Headroom|15% · not limiting") &&
            !contains(overlayLines(status, Metrics{}), "Real cap"),
        "an idle GPU Headroom reserve is shown as not limiting");
    metrics.shaderLabels.clear();
    expect(contains(overlayLines(activeStatus(), metrics), "Shaders|On"),
        "a loaded shader layer without a readable list reports On");
    metrics.shadersLoaded = false;
    expect(contains(overlayLines(activeStatus(), metrics), "Shaders|Requested, layer not loaded"),
        "requested shaders that never loaded are flagged");

    // A long profile name and value are shortened instead of overflowing.
    status = activeStatus();
    status.profileName = std::string(80, 'p');
    metrics.shadersLoaded = true;
    metrics.shaderLabels = std::vector<std::string>(20, "custom-shader");
    const auto longLines = overlayLines(status, metrics);
    const auto panel = renderPanel(panelGeometry(faceIndex(14), longLines), faceIndex(14), longLines, {});
    expect(panel.width() == columns * 8 + 24, "long text never widens the panel");
}


void testTelemetryColours() {
    struct Sample {
        uint64_t gpuBusy;
        int64_t gpuTemperatureMc;
        double cpuLoad;
        Tone gpuBusyTone;
        Tone temperatureTone;
        Tone cpuTone;
    };
    const std::array samples{
        Sample{84, 79'499, 79.49, Tone::Gpu, Tone::Gpu, Tone::Cpu},
        Sample{85, 79'500, 79.50, Tone::Elevated, Tone::Elevated, Tone::Elevated},
        Sample{96, 89'499, 94.49, Tone::Elevated, Tone::Elevated, Tone::Elevated},
        Sample{97, 89'500, 94.50, Tone::Warning, Tone::Warning, Tone::Warning},
    };
    for (const auto& sample : samples) {
        Metrics metrics;
        metrics.gpuBusyPercent = sample.gpuBusy;
        metrics.gpuTemperatureMc = sample.gpuTemperatureMc;
        metrics.cpuPercent = sample.cpuLoad;
        metrics.busiestCorePercent = sample.cpuLoad;
        const auto lines = overlayLines(activeStatus(), metrics);
        const auto* gpu = find(lines, "GPU");
        expect(gpu && gpu->labelTone == Tone::Gpu && gpu->runs.front().tone == sample.gpuBusyTone &&
                gpu->runs.back().tone == sample.temperatureTone,
            "GPU load and rounded temperature highlight their own values at the display thresholds");
        const auto* cpu = find(lines, "CPU");
        expect(cpu && cpu->labelTone == Tone::Cpu && cpu->runs.front().tone == sample.cpuTone &&
                cpu->runs.back().tone == sample.cpuTone,
            "CPU load and busiest core highlight their rounded percentages at the display thresholds");
    }

    Metrics metrics;
    metrics.gpuBusyPercent = 85;
    metrics.gpuTemperatureMc = 90'000;
    metrics.cpuPercent = 0.0;
    const auto lines = overlayLines(activeStatus(), metrics);
    const auto* memory = find(lines, "Memory");
    expect(memory && memory->labelTone == Tone::Memory && memory->runs.front().tone == Tone::Muted,
        "the memory label keeps its colour while the unavailable reading is muted");
    const auto panel = renderPanel(panelGeometry(faceIndex(24), lines), faceIndex(24), lines, {});
    for (const uint32_t colour : {0x74dedc, 0xc6b5fb, 0xf0ade1, 0xffd27d, 0xffbdad})
        expect(std::find(panel.pixels().begin(), panel.pixels().end(), colour) != panel.pixels().end(),
            "the panel raster includes telemetry label colours and both highlight colours");
}

void testNvidiaTelemetry() {
    using namespace mako::layer::present_diagnostics;
    expect(nvmlPciBusId(0, 1, 0, 0) == "0000:01:00.0" && nvmlPciBusId(0x10, 0xa3, 0x1f, 7) == "0010:a3:1f.7",
        "NVML PCI addresses use domain:bus:device.function");

    NvmlTelemetry nvidia("0000:01:00.0", MAKO_FAKE_NVML_PATH);
    const auto first = nvidia.read();
    expect(nvidia.failure().empty(), "NVML opens for a listed NVIDIA GPU");
    expect(first.busyPercent == 87 && first.vramUsedBytes == (3ULL << 30) &&
            first.vramTotalBytes == (8ULL << 30) && first.temperatureMc == 64000 &&
            first.powerUw == 180500000 && first.frequencyHz == 2505000000ULL,
        "NVML readings map to the overlay's units");
    expect(!first.gttUsedBytes && !first.gttTotalBytes, "NVIDIA GPUs report no GTT pool");
    expect(nvidia.read().busyPercent == 87, "later reads reuse the open device");

    NvmlTelemetry missingDevice("0000:02:00.0", MAKO_FAKE_NVML_PATH);
    expect(!missingDevice.read().busyPercent && !missingDevice.failure().empty() &&
            !missingDevice.read().busyPercent,
        "an unlisted PCI address stays unknown and is not retried");

    {
        NvmlTelemetry released("0000:01:00.0", MAKO_FAKE_NVML_PATH);
        (void)released.read();
    }
    void* fake = dlopen(MAKO_FAKE_NVML_PATH, RTLD_NOW | RTLD_NOLOAD);
    const auto initializations = fake ? reinterpret_cast<int (*)()>(
        dlsym(fake, "fakeNvmlInitializations")) : nullptr;
    // `nvidia` still holds one session; the closed and unlisted ones shut down.
    expect(initializations && initializations() == 1, "NVML sessions shut down with their reader");
    if (fake)
        dlclose(fake);

    NvmlTelemetry missingLibrary("0000:01:00.0", "/nonexistent/libnvidia-ml.so.1");
    expect(!missingLibrary.read().busyPercent &&
            missingLibrary.failure().find("not found") != std::string::npos,
        "a missing NVML library leaves GPU telemetry unknown");

    GpuTelemetry sysfs;
    sysfs.temperatureMc = 50000;
    mergeGpuTelemetry(sysfs, first);
    expect(sysfs.temperatureMc == 50000 && sysfs.busyPercent == 87,
        "NVML fills only readings sysfs left unknown");
}

}

int main() {
    testTexelFormats();
    testPlacement();
    testFaces();
    testCanvasText();
    testHorizontalBar();
    testFpsOnly();
    testPanelColours();
    testFrameStatistics();
    testLines();
    testTelemetryColours();
    testNvidiaTelemetry();
    std::cout << "performance overlay tests passed\n";
    return 0;
}
