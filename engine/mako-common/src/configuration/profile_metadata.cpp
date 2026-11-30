/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mako-common/configuration/profile_metadata.hpp"

#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>
#include <utility>

namespace {

    // The sidecar holds a few hundred bytes per profile; refuse anything
    // that could not be one.
    constexpr std::uintmax_t maximumFileBytes = 4U * 1024U * 1024U;
    constexpr int maximumDepth = 32;

    /// Strict, bounded JSON reader for the one shape MAKO needs. Values the
    /// caller does not ask for are validated and skipped, never stored.
    class Reader {
    public:
        explicit Reader(const std::string_view text) : text(text) {}

        bool done() {
            this->space();
            return this->position == this->text.size();
        }

        bool consume(const char expected) {
            this->space();
            if (this->position < this->text.size() && this->text[this->position] == expected) {
                ++this->position;
                return true;
            }
            return false;
        }

        bool peek(const char expected) {
            this->space();
            return this->position < this->text.size() && this->text[this->position] == expected;
        }

        std::optional<std::string> string() {
            this->space();
            if (this->position >= this->text.size() || this->text[this->position] != '"')
                return std::nullopt;
            ++this->position;
            std::string result;
            while (this->position < this->text.size()) {
                const auto byte = static_cast<unsigned char>(this->text[this->position++]);
                if (byte == '"')
                    return result;
                if (byte < 0x20)
                    return std::nullopt;
                if (byte != '\\') {
                    result.push_back(static_cast<char>(byte));
                    continue;
                }
                if (this->position >= this->text.size())
                    return std::nullopt;
                switch (this->text[this->position++]) {
                    case '"': result.push_back('"'); break;
                    case '\\': result.push_back('\\'); break;
                    case '/': result.push_back('/'); break;
                    case 'b': result.push_back('\b'); break;
                    case 'f': result.push_back('\f'); break;
                    case 'n': result.push_back('\n'); break;
                    case 'r': result.push_back('\r'); break;
                    case 't': result.push_back('\t'); break;
                    case 'u': {
                        auto unit = this->hex4();
                        if (!unit)
                            return std::nullopt;
                        char32_t codepoint = *unit;
                        // Python's json.dumps escapes non-ASCII text, so
                        // supplementary characters arrive as surrogate pairs.
                        if (codepoint >= 0xD800 && codepoint <= 0xDBFF) {
                            if (this->position + 1 >= this->text.size() ||
                                    this->text[this->position] != '\\' ||
                                    this->text[this->position + 1] != 'u')
                                return std::nullopt;
                            this->position += 2;
                            const auto low = this->hex4();
                            if (!low || *low < 0xDC00 || *low > 0xDFFF)
                                return std::nullopt;
                            codepoint = 0x10000 + ((codepoint - 0xD800) << 10) + (*low - 0xDC00);
                        } else if (codepoint >= 0xDC00 && codepoint <= 0xDFFF) {
                            return std::nullopt;
                        }
                        utf8(codepoint, result);
                        break;
                    }
                    default:
                        return std::nullopt;
                }
            }
            return std::nullopt;
        }

        /// Validate and skip any JSON value.
        bool skip(const int depth = 0) {
            if (depth > maximumDepth)
                return false;
            this->space();
            if (this->position >= this->text.size())
                return false;
            const char first = this->text[this->position];
            if (first == '"')
                return this->string().has_value();
            if (first == '{') {
                ++this->position;
                if (this->consume('}'))
                    return true;
                do {
                    if (!this->string() || !this->consume(':') || !this->skip(depth + 1))
                        return false;
                } while (this->consume(','));
                return this->consume('}');
            }
            if (first == '[') {
                ++this->position;
                if (this->consume(']'))
                    return true;
                do {
                    if (!this->skip(depth + 1))
                        return false;
                } while (this->consume(','));
                return this->consume(']');
            }
            for (const std::string_view literal : {"true", "false", "null"}) {
                if (this->text.substr(this->position, literal.size()) == literal) {
                    this->position += literal.size();
                    return true;
                }
            }
            return this->number();
        }

        /// Read an integer value, or skip anything else and report none.
        std::optional<long long> integer() {
            this->space();
            const auto start = this->position;
            if (!this->number())
                return std::nullopt;
            const auto digits = this->text.substr(start, this->position - start);
            if (digits.empty() || digits.size() > 18 ||
                    digits.find_first_not_of("-0123456789") != std::string_view::npos)
                return std::nullopt;
            return std::stoll(std::string(digits));
        }

    private:
        void space() {
            while (this->position < this->text.size() &&
                    (this->text[this->position] == ' ' || this->text[this->position] == '\n' ||
                     this->text[this->position] == '\r' || this->text[this->position] == '\t'))
                ++this->position;
        }

        bool number() {
            const auto start = this->position;
            const auto digits = [&] {
                const auto before = this->position;
                while (this->position < this->text.size() &&
                        this->text[this->position] >= '0' && this->text[this->position] <= '9')
                    ++this->position;
                return this->position > before;
            };
            if (this->position < this->text.size() && this->text[this->position] == '-')
                ++this->position;
            if (!digits())
                return false;
            if (this->position < this->text.size() && this->text[this->position] == '.') {
                ++this->position;
                if (!digits())
                    return false;
            }
            if (this->position < this->text.size() &&
                    (this->text[this->position] == 'e' || this->text[this->position] == 'E')) {
                ++this->position;
                if (this->position < this->text.size() &&
                        (this->text[this->position] == '+' || this->text[this->position] == '-'))
                    ++this->position;
                if (!digits())
                    return false;
            }
            return this->position > start;
        }

        std::optional<char32_t> hex4() {
            if (this->position + 4 > this->text.size())
                return std::nullopt;
            char32_t value = 0;
            for (int index = 0; index < 4; ++index) {
                const char digit = this->text[this->position++];
                value <<= 4;
                if (digit >= '0' && digit <= '9') value |= static_cast<char32_t>(digit - '0');
                else if (digit >= 'a' && digit <= 'f') value |= static_cast<char32_t>(digit - 'a' + 10);
                else if (digit >= 'A' && digit <= 'F') value |= static_cast<char32_t>(digit - 'A' + 10);
                else return std::nullopt;
            }
            return value;
        }

        static void utf8(const char32_t codepoint, std::string& out) {
            if (codepoint < 0x80) {
                out.push_back(static_cast<char>(codepoint));
            } else if (codepoint < 0x800) {
                out.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
                out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
            } else if (codepoint < 0x10000) {
                out.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
                out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
            } else {
                out.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
                out.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
            }
        }

        std::string_view text;
        size_t position{0};
    };

    /// Parse `{"display_name": "..."}` and other keys of one profile entry.
    bool profileEntry(Reader& reader, std::optional<std::string>& displayName) {
        if (!reader.peek('{'))
            return reader.skip(2);
        reader.consume('{');
        if (reader.consume('}'))
            return true;
        do {
            const auto key = reader.string();
            if (!key || !reader.consume(':'))
                return false;
            if (*key == "display_name" && reader.peek('"')) {
                displayName = reader.string();
                if (!displayName)
                    return false;
            } else if (!reader.skip(3)) {
                return false;
            }
        } while (reader.consume(','));
        return reader.consume('}');
    }

}

ls::ProfileDisplayNames ls::parseProfileDisplayNames(const std::string_view content) {
    Reader reader(content);
    ProfileDisplayNames names;
    std::optional<long long> version;
    bool sawProfiles = false;
    if (!reader.consume('{'))
        return {};
    if (!reader.consume('}')) {
        do {
            const auto key = reader.string();
            if (!key || !reader.consume(':'))
                return {};
            if (*key == "version") {
                version = reader.integer();
                if (!version)
                    return {};
            } else if (*key == "profiles" && reader.peek('{')) {
                sawProfiles = true;
                reader.consume('{');
                if (!reader.consume('}')) {
                    do {
                        auto profile = reader.string();
                        if (!profile || !reader.consume(':'))
                            return {};
                        std::optional<std::string> displayName;
                        if (!profileEntry(reader, displayName))
                            return {};
                        if (displayName && !displayName->empty())
                            names.insert_or_assign(std::move(*profile), std::move(*displayName));
                    } while (reader.consume(','));
                    if (!reader.consume('}'))
                        return {};
                }
            } else if (!reader.skip(1)) {
                return {};
            }
        } while (reader.consume(','));
        if (!reader.consume('}'))
            return {};
    }
    if (!reader.done() || version != profileMetadataVersion || !sawProfiles)
        return {};
    return names;
}

ls::ProfileDisplayNames ls::readProfileDisplayNames(const std::filesystem::path& file) noexcept {
    try {
        std::error_code error;
        const auto size = std::filesystem::file_size(file, error);
        if (error || size > maximumFileBytes || !std::filesystem::is_regular_file(file, error))
            return {};
        std::ifstream stream(file, std::ios::binary);
        if (!stream)
            return {};
        const std::string content{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
        return parseProfileDisplayNames(content);
    } catch (...) {
        return {};
    }
}

std::string ls::profileLabel(const std::string_view name, const ProfileDisplayNames& names) {
    if (const auto found = names.find(std::string(name)); found != names.end())
        return found->second;
    if (name == defaultProfileName)
        return defaultProfileLabel;
    return std::string(name);
}

std::vector<std::string> ls::profileListLabels(const std::span<const std::string> profileNames,
        const ProfileDisplayNames& names) {
    std::vector<std::string> labels;
    labels.reserve(profileNames.size());
    std::unordered_map<std::string, size_t> uses;
    for (const auto& name : profileNames)
        ++uses[labels.emplace_back(profileLabel(name, names))];
    for (size_t index = 0; index < labels.size(); ++index) {
        const auto& name = profileNames[index];
        if (uses[labels[index]] > 1 && labels[index] != name && name != defaultProfileName)
            labels[index] += " (" + name + ")";
    }
    return labels;
}

std::string ls::profileListLabel(const std::string_view name, const ProfileDisplayNames& names) {
    std::vector<std::string> profiles;
    profiles.reserve(names.size() + 1);
    profiles.emplace_back(name);
    for (const auto& entry : names)
        if (entry.first != name)
            profiles.push_back(entry.first);
    return profileListLabels(profiles, names).front();
}
