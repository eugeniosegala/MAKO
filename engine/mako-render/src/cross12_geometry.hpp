/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <cstdint>
#include <optional>

#include <vulkan/vulkan_core.h>

namespace mako::layer {
    /// Return p for an exact p/(p-1) Cross12 pair: 2x, 3:2, 4:3, 5:4 or 6:5.
    /// Both axes must use the same ratio and the source extent must divide the
    /// denominator so the presentation extent is integral.
    [[nodiscard]] constexpr std::optional<uint32_t> cross12RatioPeriod(
            const VkExtent2D source, const VkExtent2D presentation) noexcept {
        if (source.width == 0 || source.height == 0)
            return std::nullopt;
        for (const uint32_t period : {2U, 3U, 4U, 5U, 6U}) {
            const uint32_t denominator = period - 1U;
            if (source.width % denominator != 0 ||
                    source.height % denominator != 0)
                continue;
            if (static_cast<uint64_t>(presentation.width) * denominator ==
                        static_cast<uint64_t>(source.width) * period &&
                    static_cast<uint64_t>(presentation.height) * denominator ==
                        static_cast<uint64_t>(source.height) * period)
                return period;
        }
        return std::nullopt;
    }
}
