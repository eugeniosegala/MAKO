/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

namespace vk {

    /// The saved pipeline cache: a MAKO header with the payload's size and checksum, then the driver's own cache data.
    /// Vulkan requires drivers to check only the data's header, so a file left half-written by an interrupted save, or
    /// by two games saving at once, could reach the driver garbled. A payload that fails this check is not used, and the
    /// driver compiles its pipelines again. Earlier raw files and this format are rejected by each other's readers, so a
    /// rollback also just compiles again.
    namespace pipeline_cache_file {

        inline constexpr std::array<char, 8> magic{'M', 'A', 'K', 'O', 'P', 'C', '1', '\0'};
        inline constexpr size_t headerSize = 24;

        /// 64-bit FNV-1a: corruption detection, not security.
        [[nodiscard]] inline uint64_t checksum(std::span<const uint8_t> data) noexcept {
            uint64_t hash = 0xcbf29ce484222325ULL;
            for (const uint8_t byte : data) {
                hash ^= byte;
                hash *= 0x100000001b3ULL;
            }
            return hash;
        }

        [[nodiscard]] inline std::vector<uint8_t> encode(std::span<const uint8_t> payload) {
            std::vector<uint8_t> file(headerSize + payload.size());
            const uint64_t size = payload.size();
            const uint64_t sum = checksum(payload);
            std::memcpy(file.data(), magic.data(), magic.size());
            std::memcpy(file.data() + 8, &size, sizeof(size));
            std::memcpy(file.data() + 16, &sum, sizeof(sum));
            if (!payload.empty())
                std::memcpy(file.data() + headerSize, payload.data(), payload.size());
            return file;
        }

        /// The driver data of an intact file; nothing for a damaged, truncated, foreign or empty one.
        [[nodiscard]] inline std::optional<std::vector<uint8_t>> decode(std::span<const uint8_t> file) {
            if (file.size() < headerSize || std::memcmp(file.data(), magic.data(), magic.size()) != 0)
                return std::nullopt;
            uint64_t size{};
            uint64_t sum{};
            std::memcpy(&size, file.data() + 8, sizeof(size));
            std::memcpy(&sum, file.data() + 16, sizeof(sum));
            const auto payload = file.subspan(headerSize);
            if (size != payload.size() || checksum(payload) != sum)
                return std::nullopt;
            return std::vector<uint8_t>(payload.begin(), payload.end());
        }

    }

}
