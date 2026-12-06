/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "color_pipeline.hpp"

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <string_view>

using namespace mako;

namespace {
    void expect(const bool condition, const std::string_view message) {
        if (condition)
            return;
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

int main() {
    // MAKO Scaler's SMAA stage thresholds gamma-encoded SDR luma: both SDR
    // exchange encodings qualify in the scaler's input formats, every HDR
    // encoding is reported as HDR output whatever its storage, and a format
    // the blend pass cannot write is rejected.
    for (const auto encoding : {backend::FrameEncoding::Sdr8,
            backend::FrameEncoding::SdrHighPrecision}) {
        for (const auto format : {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R16G16B16A16_SFLOAT})
            expect(layer::spatialAntiAliasingColor(encoding, format) ==
                    layer::SpatialAntiAliasingColor::Supported,
                "SDR frames must qualify for MAKO Scaler anti-aliasing");
        expect(layer::spatialAntiAliasingColor(encoding, VK_FORMAT_A2B10G10R10_UNORM_PACK32) ==
                layer::SpatialAntiAliasingColor::InputFormat,
            "MAKO Scaler anti-aliasing must reject a format its blend pass cannot write");
    }
    for (const auto encoding : {backend::FrameEncoding::ScRgbLinear,
            backend::FrameEncoding::Hdr10Pq, backend::FrameEncoding::Hdr10PqPacked}) {
        for (const auto format : {VK_FORMAT_R16G16B16A16_SFLOAT,
                VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_R8G8B8A8_UNORM})
            expect(layer::spatialAntiAliasingColor(encoding, format) ==
                    layer::SpatialAntiAliasingColor::HdrOutput,
                "HDR frames must not use SDR anti-aliasing thresholds");
    }
    // The source copy blits into the UNORM exchange format, which decodes an
    // sRGB-format swapchain to linear light; the SMAA edge pass re-encodes it.
    for (const auto format : {VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_B8G8R8A8_SRGB}) {
        const auto pipeline = layer::classifySwapchainColor(format, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR);
        expect(layer::sourceCopyDecodesSrgb(format) &&
                pipeline.exchangeFormat == VK_FORMAT_R8G8B8A8_UNORM,
            "an sRGB-format swapchain's source copy holds linear light");
    }
    for (const auto format : {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8A8_UNORM,
            VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_R16G16B16A16_SFLOAT})
        expect(!layer::sourceCopyDecodesSrgb(format),
            "UNORM and float swapchains keep their encoded values in the source copy");

    for (const auto encoding : {backend::FrameEncoding::Sdr8,
            backend::FrameEncoding::SdrHighPrecision, backend::FrameEncoding::ScRgbLinear,
            backend::FrameEncoding::Hdr10Pq, backend::FrameEncoding::Hdr10PqPacked}) {
        const auto full = encoding == backend::FrameEncoding::Sdr8
            ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_R16G16B16A16_SFLOAT;
        const bool pq = encoding == backend::FrameEncoding::Hdr10Pq ||
            encoding == backend::FrameEncoding::Hdr10PqPacked;
        expect(layer::hdrScalingInputFormat(encoding, full, false, true) == full &&
                layer::hdrScalingInputFormat(encoding, full, true, false) == full,
            "HDR compact storage requires both opt-in and device support");
        expect(layer::hdrScalingInputFormat(encoding, full, true, true) ==
                (pq ? VK_FORMAT_A2B10G10R10_UNORM_PACK32 : full),
            "Only bounded HDR PQ inputs may use compact storage; SDR and linear HDR stay unchanged");
    }
    for (auto encoding : {backend::FrameEncoding::Sdr8,
            backend::FrameEncoding::SdrHighPrecision,
            backend::FrameEncoding::Hdr10Pq,
            backend::FrameEncoding::Hdr10PqPacked,
            backend::FrameEncoding::ScRgbLinear}) {
        const bool hdr = encoding == backend::FrameEncoding::Hdr10Pq ||
            encoding == backend::FrameEncoding::Hdr10PqPacked ||
            encoding == backend::FrameEncoding::ScRgbLinear;
        for (bool backendAvailable : {false, true}) {
            const layer::SwapchainColorPipeline pipeline{
                .encoding = encoding,
                .generationSupported = backendAvailable,
                .hdr = hdr,
            };
            expect(layer::hdrShaderPrecisionSupported(pipeline, false) == hdr,
                "HDR shader precision must work with no FG backend");
            expect(!layer::hdrShaderPrecisionSupported(pipeline, true),
                "Disabled HDR must never request compact shader storage");
        }
    }
    expect(!layer::hdrShaderPrecisionSupported({.hdr = true}, false),
        "Unclassified HDR must not request a precision transition");
    // Native 8-bit and 10-bit sRGB are both SDR. This guards against treating
    // "more bits" as HDR and producing the washed-out transfer-function bug.
    const auto sdr = layer::classifySwapchainColor(
        VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR
    );
    expect(sdr.generationSupported, "8-bit sRGB should be supported");
    expect(sdr.encoding == backend::FrameEncoding::Sdr8,
        "8-bit sRGB should select the SDR transport");
    expect(!sdr.hdr, "8-bit sRGB should not be HDR");
    expect(layer::spatialScalingColorSupported(sdr),
        "validated 8-bit SDR should support spatial scaling");

    const auto sdr10 = layer::classifySwapchainColor(
        VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR
    );
    expect(sdr10.generationSupported, "10-bit SDR should remain supported");
    expect(sdr10.encoding == backend::FrameEncoding::SdrHighPrecision,
        "10-bit SDR must not activate HDR model semantics");
    expect(!sdr10.hdr, "10-bit SDR should not be classified as HDR");
    expect(layer::spatialScalingColorSupported(sdr10),
        "validated high-precision SDR should support spatial scaling");

    // Below Gamescope the colour space can already be normalized to sRGB.
    // Confirmed compositor feedback plus an HDR-capable format recovers PQ;
    // the later 8-bit case proves feedback cannot leak HDR into normal SDR.
    const auto gamescopeHdr10 = layer::classifySwapchainColor(
        VK_FORMAT_A2B10G10R10_UNORM_PACK32,
        VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,
        true
    );
    expect(gamescopeHdr10.generationSupported,
        "Gamescope-normalized HDR10 should remain supported below WSI");
    expect(gamescopeHdr10.encoding == backend::FrameEncoding::Hdr10Pq,
        "Gamescope-normalized packed 10-bit should recover PQ semantics");
    expect(gamescopeHdr10.hdr,
        "Gamescope-normalized packed 10-bit should be classified as HDR");
    expect(layer::spatialScalingColorSupported(gamescopeHdr10),
        "classified HDR must use the high-precision scaler");
    expect(gamescopeHdr10.source == "gamescope-normalized",
        "Gamescope-normalized HDR10 should identify its recovered source");

    // Compression is allowed only across the device boundary and only when
    // both Vulkan devices support the packed format. Float remains the safe
    // fallback and the internal model representation.
    auto packedGamescopeHdr10 = gamescopeHdr10;
    expect(!layer::enablePackedHdr10Transport(
            packedGamescopeHdr10, true, false),
        "Packed HDR10 must not activate when the backend cannot import it");
    expect(packedGamescopeHdr10.encoding == backend::FrameEncoding::Hdr10Pq,
        "An unsupported packed path must preserve float HDR10 transport");
    expect(layer::enablePackedHdr10Transport(
            packedGamescopeHdr10, true, true),
        "Packed HDR10 should activate when both Vulkan devices support it");
    expect(packedGamescopeHdr10.encoding ==
            backend::FrameEncoding::Hdr10PqPacked,
        "Packed HDR10 selected the wrong backend encoding");
    expect(packedGamescopeHdr10.exchangeFormat ==
            VK_FORMAT_A2B10G10R10_UNORM_PACK32,
        "Packed HDR10 must use the canonical 32-bit exchange format");
    expect(packedGamescopeHdr10.packedHdr10Transport,
        "Packed HDR10 should be visible in runtime diagnostics");
    expect(layer::transportBytesPerPixel(
            backend::FrameEncoding::Hdr10PqPacked) == 4 &&
            layer::transportBytesPerPixel(
                backend::FrameEncoding::Hdr10Pq) == 8,
        "Packed HDR10 must halve nominal transport bytes per pixel");

    constexpr size_t steamDeckPixels = 1280 * 800;
    constexpr size_t adaptiveThreeXTransportImages = 2 + 2;
    const size_t packedBytes = steamDeckPixels *
        adaptiveThreeXTransportImages *
        layer::transportBytesPerPixel(
            backend::FrameEncoding::Hdr10PqPacked
        );
    const size_t floatBytes = steamDeckPixels *
        adaptiveThreeXTransportImages *
        layer::transportBytesPerPixel(backend::FrameEncoding::Hdr10Pq);
    expect(floatBytes - packedBytes == 16'384'000,
        "Steam Deck Adaptive 3x transport should save 16.384 MB nominally");

    // scRGB is already linear float HDR and therefore does not use the PQ pack
    // conversion used by HDR10.
    const auto gamescopeScrgb = layer::classifySwapchainColor(
        VK_FORMAT_R16G16B16A16_SFLOAT,
        VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,
        true
    );
    expect(gamescopeScrgb.encoding == backend::FrameEncoding::ScRgbLinear,
        "Gamescope-normalized float swapchains should recover scRGB semantics");
    expect(gamescopeScrgb.source == "gamescope-normalized",
        "Gamescope-normalized scRGB should identify its recovered source");

    const auto gamescopeSdr8 = layer::classifySwapchainColor(
        VK_FORMAT_B8G8R8A8_SRGB,
        VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,
        true
    );
    expect(gamescopeSdr8.encoding == backend::FrameEncoding::Sdr8,
        "Gamescope HDR feedback must not reclassify an 8-bit SDR swapchain");
    expect(!gamescopeSdr8.hdr,
        "Gamescope HDR feedback must preserve 8-bit SDR semantics");

    // Classification is deliberately stateless. An SDR -> HDR -> SDR
    // feedback transition for the same normalized 10-bit format must restore
    // the high-precision SDR pipeline rather than retaining PQ semantics from
    // the preceding frame-generation context.
    const auto recoveredSdr10 = layer::classifySwapchainColor(
        VK_FORMAT_A2B10G10R10_UNORM_PACK32,
        VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,
        false
    );
    expect(recoveredSdr10.generationSupported,
        "SDR recovery after Gamescope HDR should remain supported");
    expect(recoveredSdr10.encoding == backend::FrameEncoding::SdrHighPrecision,
        "SDR recovery retained HDR10/PQ transport semantics");
    expect(!recoveredSdr10.hdr &&
            recoveredSdr10.source == "application" &&
            !recoveredSdr10.packedHdr10Transport,
        "HDR state leaked into the recovered SDR pipeline");

    using layer::ZinkWaylandSdr;
    expect(layer::nativeZinkWaylandSdrPolicy(nullptr) == ZinkWaylandSdr::AssumeSrgb &&
            layer::nativeZinkWaylandSdrPolicy("1") == ZinkWaylandSdr::AssumeSrgb &&
            layer::nativeZinkWaylandSdrPolicy("0") == ZinkWaylandSdr::Disabled,
        "native Wayland Zink must work with ordinary launch options and respect an explicit opt-out");
    constexpr ZinkWaylandSdr zinkPolicies[] = {
        ZinkWaylandSdr::Unidentified, ZinkWaylandSdr::AssumeSrgb, ZinkWaylandSdr::Disabled
    };
    for (const auto zinkWaylandSdr : zinkPolicies) {
        for (const auto format : {
                VK_FORMAT_A2B10G10R10_UNORM_PACK32,
                VK_FORMAT_A2R10G10B10_UNORM_PACK32}) {
            const auto hdr10 = layer::classifySwapchainColor(
                format, VK_COLOR_SPACE_HDR10_ST2084_EXT, false, zinkWaylandSdr
            );
            expect(hdr10.generationSupported && hdr10.hdr &&
                    hdr10.encoding == backend::FrameEncoding::Hdr10Pq,
                "explicit HDR10 should select PQ-to-scRGB conversion");
        }
        const auto scrgb = layer::classifySwapchainColor(
            VK_FORMAT_R16G16B16A16_SFLOAT,
            VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT, false, zinkWaylandSdr
        );
        expect(scrgb.generationSupported && scrgb.hdr &&
                scrgb.encoding == backend::FrameEncoding::ScRgbLinear,
            "explicit scRGB should use the native linear HDR model path");
    }

    const auto badScrgb = layer::classifySwapchainColor(
        VK_FORMAT_A2B10G10R10_UNORM_PACK32,
        VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT
    );
    expect(!badScrgb.generationSupported,
        "invalid packed scRGB combinations should fail safely");
    expect(!layer::spatialScalingColorSupported(badScrgb),
        "an invalid scRGB pair must not inherit the default SDR scaler encoding");

    const auto hlg = layer::classifySwapchainColor(
        VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_COLOR_SPACE_HDR10_HLG_EXT
    );
    expect(!hlg.generationSupported, "HLG should pass through until implemented");
    expect(hlg.hdr, "unsupported HLG should still be diagnosed as HDR");
    expect(!layer::spatialScalingColorSupported(hlg),
        "unsupported HDR must not inherit the default SDR scaler encoding");

    const auto unsupportedWideColor = layer::classifySwapchainColor(
        VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_DISPLAY_P3_NONLINEAR_EXT
    );
    expect(!unsupportedWideColor.generationSupported,
        "unvalidated wide colour should pass through");
    expect(!layer::spatialScalingColorSupported(unsupportedWideColor),
        "unvalidated wide colour must not enter spatial scaling");

    for (const auto format : {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_B8G8R8A8_SRGB,
            VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB}) {
        const auto zinkSdr = layer::classifySwapchainColor(
            format, VK_COLOR_SPACE_PASS_THROUGH_EXT, false, ZinkWaylandSdr::AssumeSrgb
        );
        expect(zinkSdr.generationSupported && layer::spatialScalingColorSupported(zinkSdr) &&
                zinkSdr.encoding == backend::FrameEncoding::Sdr8 &&
                zinkSdr.exchangeFormat == VK_FORMAT_R8G8B8A8_UNORM &&
                !zinkSdr.hdr && zinkSdr.source == "zink-wayland-sdr",
            "ordinary native Wayland Zink SDR should use the existing RGBA8 pipeline");
        const auto disabled = layer::classifySwapchainColor(
            format, VK_COLOR_SPACE_PASS_THROUGH_EXT, false, ZinkWaylandSdr::Disabled
        );
        expect(!disabled.generationSupported && !layer::spatialScalingColorSupported(disabled) &&
                disabled.source == "zink-wayland-opt-out" && disabled.name == "unclassified-pass-through",
            "the per-game opt-out should retain real frames and explain the fallback");
        for (const bool gamescopeHdr : {false, true}) {
            const auto passThrough = layer::classifySwapchainColor(
                format, VK_COLOR_SPACE_PASS_THROUGH_EXT, gamescopeHdr
            );
            expect(!passThrough.generationSupported && !layer::spatialScalingColorSupported(passThrough),
                "unidentified pass-through must retain real frames");
        }
        expect(!layer::classifySwapchainColor(format, VK_COLOR_SPACE_PASS_THROUGH_EXT,
                true, ZinkWaylandSdr::AssumeSrgb).generationSupported,
            "conflicting HDR feedback must exclude the SDR override");
        expect(!layer::classifySwapchainColor(format, VK_COLOR_SPACE_DISPLAY_P3_NONLINEAR_EXT,
                false, ZinkWaylandSdr::AssumeSrgb).generationSupported,
            "the SDR override must preserve explicit wide-gamut colour spaces");
    }
    for (const auto format : {VK_FORMAT_A2B10G10R10_UNORM_PACK32,
            VK_FORMAT_A2R10G10B10_UNORM_PACK32, VK_FORMAT_R16G16B16A16_SFLOAT}) {
        for (const bool gamescopeHdr : {false, true}) {
            for (const auto zinkWaylandSdr : zinkPolicies) {
                const auto deepPassThrough = layer::classifySwapchainColor(
                    format, VK_COLOR_SPACE_PASS_THROUGH_EXT, gamescopeHdr, zinkWaylandSdr
                );
                expect(!deepPassThrough.generationSupported &&
                        !layer::spatialScalingColorSupported(deepPassThrough) &&
                        deepPassThrough.name == "unclassified-pass-through",
                    "deep pass-through must keep real frames for every combination of SDR and HDR hints");
            }
        }
    }

    std::cout << "All swapchain colour-pipeline tests passed.\n";
    return 0;
}
