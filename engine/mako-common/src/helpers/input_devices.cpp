/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mako-common/helpers/input_devices.hpp"

#include <cstdint>
#include <exception>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include <unistd.h>

namespace {
    // sysfs prints each capability bitmap as hexadecimal kernel longs,
    // most significant first. Every supported kernel is 64-bit.
    constexpr unsigned capabilityWordBits = 64;

    std::vector<uint64_t> capabilityWords(const std::filesystem::path& file) {
        std::ifstream stream(file);
        std::string line;
        if (!stream || !std::getline(stream, line) || line.size() > 4096)
            return {};
        std::vector<uint64_t> words;
        std::istringstream tokens(line);
        std::string token;
        while (tokens >> token) {
            try {
                words.push_back(std::stoull(token, nullptr, 16));
            } catch (const std::exception&) {
                return {};
            }
        }
        // Least significant word first, so word i holds bits [64 i, 64 i + 63].
        return {words.rbegin(), words.rend()};
    }

    bool bit(const std::vector<uint64_t>& words, const unsigned code) {
        const unsigned word = code / capabilityWordBits;
        return word < words.size() && ((words[word] >> (code % capabilityWordBits)) & 1U) != 0;
    }
}

ls::FgInputDeviceAccess ls::fgInputDeviceAccess(const std::filesystem::path& devices,
        const std::filesystem::path& sysfs) {
    FgInputDeviceAccess access;
    try {
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(devices, error)) {
            const auto name = entry.path().filename().string();
            if (name.rfind("event", 0) != 0)
                continue;
            const auto capabilities = sysfs / name / "device" / "capabilities";
            const auto keys = capabilityWords(capabilities / "key");
            const auto absolute = capabilityWords(capabilities / "abs");
            const auto relative = capabilityWords(capabilities / "rel");
            const uint8_t kind = fgInputDeviceKind([&](const unsigned type, const unsigned code) {
                return bit(type == EV_KEY ? keys : type == EV_ABS ? absolute : relative, code);
            });
            if (!kind)
                continue;
            access.present |= kind;
            if (::access(entry.path().c_str(), R_OK) == 0)
                access.readable |= kind;
        }
    } catch (const std::exception&) {
        // Advisory: an unreadable directory reports nothing.
    }
    return access;
}
