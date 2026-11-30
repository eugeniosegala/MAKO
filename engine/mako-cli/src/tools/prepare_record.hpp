/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

// prepared.json in the shared MAKO FG shader cache. mako-cli prepare-mako-fg writes it; MAKO Decky and the Qt app
// read it independently, and plugin/tests/test_mako_fg_shader_contract.py keeps the three readings in agreement.

#include <array>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

namespace mako::cli::prepare_mako_fg {

    inline constexpr int recordSchema = 1;
    inline constexpr std::string_view recordFile = "prepared.json";
    inline constexpr std::string_view lockFile = "prepare.lock";

    /// One preparation: "preparing", then "ready", "failed" or "unavailable". `identity` names everything
    /// that decides the compiled shaders, so a different identity means the cache must be prepared again.
    struct Record {
        std::string state;
        std::string identity;
        unsigned completedSteps{};
        unsigned totalSteps{};
        int64_t startedAt{};
        std::optional<int64_t> finishedAt;
        std::optional<double> seconds;
        std::optional<std::string> error;
    };

    inline std::string jsonString(std::string_view text) {
        std::string quoted = "\"";
        for (const char c : text) {
            if (c == '"' || c == '\\') {
                quoted += '\\';
                quoted += c;
            } else if (c == '\n') {
                quoted += "\\n";
            } else if (static_cast<unsigned char>(c) < 0x20) {
                std::array<char, 7> escaped{};
                std::snprintf(escaped.data(), escaped.size(), "\\u%04x", static_cast<unsigned>(c));
                quoted += escaped.data();
            } else {
                quoted += c;
            }
        }
        return quoted + '"';
    }

    inline std::string serialize(const Record& record) {
        std::string json = "{\n";
        json += "  \"schema\": " + std::to_string(recordSchema) + ",\n";
        json += "  \"state\": " + jsonString(record.state) + ",\n";
        json += "  \"identity\": " + jsonString(record.identity) + ",\n";
        json += "  \"completed_steps\": " + std::to_string(record.completedSteps) + ",\n";
        json += "  \"total_steps\": " + std::to_string(record.totalSteps) + ",\n";
        json += "  \"started_at\": " + std::to_string(record.startedAt) + ",\n";
        json += "  \"finished_at\": " + (record.finishedAt ? std::to_string(*record.finishedAt) : "null") + ",\n";
        std::array<char, 32> seconds{};
        if (record.seconds)
            std::snprintf(seconds.data(), seconds.size(), "%.1f", *record.seconds);
        json += "  \"seconds\": " + (record.seconds ? std::string(seconds.data()) : "null") + ",\n";
        json += "  \"error\": " + (record.error ? jsonString(*record.error) : "null") + "\n}\n";
        return json;
    }

    /// Read one string member of a record this tool wrote. Anything else reads as absent, and the cache is then
    /// prepared again.
    inline std::optional<std::string> recordString(std::string_view json, std::string_view key) {
        const std::string marker = "\"" + std::string(key) + "\": \"";
        const size_t start = json.find(marker);
        if (start == std::string_view::npos)
            return std::nullopt;
        std::string value;
        for (size_t i = start + marker.size(); i < json.size(); ++i) {
            const char c = json[i];
            if (c == '"')
                return value;
            if (c != '\\') {
                value += c;
                continue;
            }
            if (++i == json.size())
                return std::nullopt;
            if (json[i] == 'n')
                value += '\n';
            else if (json[i] == '"' || json[i] == '\\')
                value += json[i];
            else
                return std::nullopt;
        }
        return std::nullopt;
    }

    /// Whether a saved record shows a finished preparation for this identity.
    inline bool preparedFor(std::string_view json, std::string_view identity) {
        return json.find("\"schema\": " + std::to_string(recordSchema) + ",") != std::string_view::npos &&
            recordString(json, "state") == "ready" && recordString(json, "identity") == identity;
    }

}
