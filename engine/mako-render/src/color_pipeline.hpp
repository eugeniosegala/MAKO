/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "mako-backend/mako.hpp"

#include <cstddef>
#include <string_view>

#include <vulkan/vulkan_core.h>

namespace mako::layer {

    /// Only bounded PQ may use UNORM storage. Linear HDR must retain its range.
    [[nodiscard]] constexpr VkFormat hdrScalingInputFormat(
            backend::FrameEncoding encoding, VkFormat fullPrecision,
            bool reducedPrecision, bool packedSupported) noexcept {
        return reducedPrecision && packedSupported &&
            (encoding == backend::FrameEncoding::Hdr10Pq ||
             encoding == backend::FrameEncoding::Hdr10PqPacked)
            ? VK_FORMAT_A2B10G10R10_UNORM_PACK32 : fullPrecision;
    }

    enum class ZinkWaylandSdr { Unidentified, AssumeSrgb, Disabled };
    [[nodiscard]] ZinkWaylandSdr nativeZinkWaylandSdrPolicy(const char* setting);

    /// Colour handling selected from the complete Vulkan surface-format pair.
    /// `hdr` describes transfer-function semantics, not component bit depth:
    /// a 10-bit UNORM/sRGB pair is still SDR, while the same packed format with
    /// confirmed PQ semantics is HDR10. Keeping those concepts separate avoids
    /// washed-out output from interpreting SDR code values as PQ (or reverse).
    struct SwapchainColorPipeline {
        backend::FrameEncoding encoding{backend::FrameEncoding::Sdr8};
        VkFormat exchangeFormat{VK_FORMAT_R8G8B8A8_UNORM};
        bool generationSupported{true};
        bool hdr{false};
        std::string_view source{"application"};
        bool packedHdr10Transport{false};
        std::string_view name{"sdr-8-bit"};
        std::string_view reason{};
    };

    /// Shader storage is independent of whether an FG backend was provisioned.
    [[nodiscard]] constexpr bool hdrShaderPrecisionSupported(
            const SwapchainColorPipeline& pipeline,
            const bool hdrExposureDisabled) noexcept {
        return !hdrExposureDisabled && pipeline.hdr &&
            (pipeline.encoding == backend::FrameEncoding::Hdr10Pq ||
             pipeline.encoding == backend::FrameEncoding::Hdr10PqPacked ||
             pipeline.encoding == backend::FrameEncoding::ScRgbLinear);
    }

    /// Scaling preserves the classified encoding in high-precision exchange
    /// images. Unsupported format/colour-space pairs must fail closed.
    [[nodiscard]] constexpr bool spatialScalingColorSupported(
            const SwapchainColorPipeline& pipeline) noexcept {
        return pipeline.generationSupported;
    }

    /// Whether the scaler's source copy holds linear light: a blit from an
    /// sRGB-format swapchain image into the UNORM exchange format decodes it.
    [[nodiscard]] constexpr bool sourceCopyDecodesSrgb(const VkFormat applicationFormat) noexcept {
        return applicationFormat == VK_FORMAT_R8G8B8A8_SRGB ||
            applicationFormat == VK_FORMAT_B8G8R8A8_SRGB;
    }

    /// MAKO Scaler's SMAA stage detects edges in luma with SDR thresholds,
    /// which needs gamma-encoded colour: SDR frames qualify in 8-bit or
    /// high-precision storage, and the edge pass re-encodes a source copy that
    /// sourceCopyDecodesSrgb() reports as linear. HDR10 PQ and linear scRGB
    /// would need separately tuned thresholds. The blend pass writes RGBA8 or
    /// RGBA16F.
    enum class SpatialAntiAliasingColor { Supported, HdrOutput, InputFormat };
    [[nodiscard]] constexpr SpatialAntiAliasingColor spatialAntiAliasingColor(
            const backend::FrameEncoding encoding, const VkFormat inputFormat) noexcept {
        if (encoding != backend::FrameEncoding::Sdr8 &&
                encoding != backend::FrameEncoding::SdrHighPrecision)
            return SpatialAntiAliasingColor::HdrOutput;
        if (inputFormat != VK_FORMAT_R8G8B8A8_UNORM &&
                inputFormat != VK_FORMAT_R16G16B16A16_SFLOAT)
            return SpatialAntiAliasingColor::InputFormat;
        return SpatialAntiAliasingColor::Supported;
    }

    /// Classify a swapchain without relying on VkFormat enum ordering.
    /// Gamescope may consume the application's HDR colour space before lower
    /// layers see VkSwapchainCreateInfoKHR, so confirmed application feedback
    /// is used only to recover semantics for an HDR-capable 10/16-bit format.
    /// Native Wayland Zink games ordinarily use the compositor's sRGB default
    /// for 8-bit pass-through. A colour-managed client can disable that assumption.
    [[nodiscard]] SwapchainColorPipeline classifySwapchainColor(
        VkFormat format, VkColorSpaceKHR colorSpace,
        bool gamescopeHdrActive = false,
        ZinkWaylandSdr zinkWaylandSdr = ZinkWaylandSdr::Unidentified
    );

    /// Select the compact HDR10 boundary representation only when the game
    /// device can export it and the backend device can import/write it. This is
    /// boundary transport compression: model/intermediate images remain linear
    /// 16-bit float so interpolation quality is not reduced.
    [[nodiscard]] bool enablePackedHdr10Transport(
        SwapchainColorPipeline& pipeline,
        bool applicationDeviceSupported,
        bool backendDeviceSupported
    );

    [[nodiscard]] size_t transportBytesPerPixel(
        backend::FrameEncoding encoding
    );

}
