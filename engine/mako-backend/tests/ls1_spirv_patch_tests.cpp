/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "extraction/spirv_image_format.hpp"
#include "mako-common/helpers/errors.hpp"

#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
    constexpr uint32_t spirvMagic = 0x07230203;
    constexpr uint32_t opCapability = 17;
    constexpr uint32_t opTypeImage = 25;
    constexpr uint32_t capabilityShader = 1;
    constexpr uint32_t capabilityStorageImageExtendedFormats = 49;
    constexpr uint32_t capabilityStorageImageWriteWithoutFormat = 56;
    constexpr uint32_t imageFormatRgba8 = 4;
    constexpr uint32_t imageFormatR8Snorm = 20;

    void require(const bool condition, const std::string& message) {
        if (!condition)
            throw std::runtime_error(message);
    }

    [[nodiscard]] std::vector<uint8_t> shaderWords() {
        const std::vector<uint32_t> words{
            spirvMagic, 0x00010000, 0, 16, 0,
            (2U << 16U) | opCapability, capabilityShader,
            (2U << 16U) | opCapability,
                capabilityStorageImageWriteWithoutFormat,
            (9U << 16U) | opTypeImage,
                1, 2, 2, 0, 0, 0, 2, 0,
        };
        std::vector<uint8_t> bytes(words.size() * sizeof(uint32_t));
        std::memcpy(bytes.data(), words.data(), bytes.size());
        return bytes;
    }

    [[nodiscard]] std::vector<uint8_t> shaderWithoutPatchableCapability() {
        auto bytes = shaderWords();
        const uint32_t capability = capabilityShader;
        std::memcpy(
            bytes.data() + 8 * sizeof(uint32_t),
            &capability,
            sizeof(capability)
        );
        return bytes;
    }

    [[nodiscard]] uint32_t readWord(
            const std::vector<uint8_t>& bytes, const size_t index) {
        uint32_t result{};
        std::memcpy(
            &result, bytes.data() + index * sizeof(uint32_t), sizeof(result)
        );
        return result;
    }

    void testRgba8Patch() {
        auto shader = shaderWords();
        mako::backend::detail::patchStorageImageFormat(
            shader, imageFormatRgba8
        );
        require(readWord(shader, 8) == capabilityShader,
            "Rgba8 retained the write-without-format capability");
        require(readWord(shader, 17) == imageFormatRgba8,
            "Rgba8 did not patch the storage image format");
    }

    void testExtendedFormatPatch() {
        auto shader = shaderWords();
        mako::backend::detail::patchStorageImageFormat(
            shader, imageFormatR8Snorm
        );
        require(readWord(shader, 8) == capabilityStorageImageExtendedFormats,
            "R8Snorm did not declare StorageImageExtendedFormats");
        require(readWord(shader, 17) == imageFormatR8Snorm,
            "R8Snorm did not patch the storage image format");
    }

    void testLsfgFormats() {
        for (const uint32_t format : {2U, 4U, 11U, 15U}) {
            auto shader = shaderWords();
            mako::backend::detail::patchStorageImageFormat(shader, format);
            require(readWord(shader, 17) == format,
                "LSFG storage image format did not match its image owner");
            require(readWord(shader, 8) == ((format == 11U || format == 15U) ? 49U : 1U),
                "LSFG scalar image capability was incorrect");
        }
    }

    void testUnknownFormatKeepsWriteWithoutFormat() {
        auto shader = shaderWords();
        mako::backend::detail::patchStorageImageFormat(shader, 0U);
        require(readWord(shader, 8) == capabilityStorageImageWriteWithoutFormat,
            "Unknown format dropped the write-without-format capability");
        require(readWord(shader, 17) == 0U,
            "Unknown format did not keep a format-less storage image");
        auto declaredOnlyShader = shaderWithoutPatchableCapability();
        try {
            mako::backend::detail::patchStorageImageFormat(declaredOnlyShader, 0U);
            throw std::runtime_error(
                "Unknown format accepted a shader without write-without-format"
            );
        } catch (const ls::error&) {
        }
    }

    // LSFG generation is translated format-less, then specialised to the
    // RGBA8, RGBA16F and packed 10-bit outputs from that one source.
    void testFormatLessGenerationSpecialisesThreeWays() {
        auto source = shaderWords();
        mako::backend::detail::patchStorageImageFormat(source, 0U);
        for (const uint32_t format : {4U, 2U, 11U}) {
            auto copy = source;
            mako::backend::detail::patchStorageImageFormat(copy, format);
            require(readWord(copy, 17) == format,
                "format-less generation did not take its output format");
        }
    }

    void testMissingExtendedFormatCapabilityFailsClosed() {
        auto shader = shaderWithoutPatchableCapability();
        try {
            mako::backend::detail::patchStorageImageFormat(
                shader, imageFormatR8Snorm
            );
            throw std::runtime_error(
                "R8Snorm patch accepted a shader without a capability slot"
            );
        } catch (const ls::error&) {
        }
    }
}

int main() {
    try {
        testRgba8Patch();
        testExtendedFormatPatch();
        testLsfgFormats();
        testFormatLessGenerationSpecialisesThreeWays();
        testUnknownFormatKeepsWriteWithoutFormat();
        testMissingExtendedFormatCapabilityFailsClosed();
    } catch (const std::exception& error) {
        std::cerr << "LS1 SPIR-V patch test failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
