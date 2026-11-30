/* SPDX-License-Identifier: GPL-3.0-or-later */
// The saved Vulkan pipeline cache reaches the driver only when its checksum proves it intact.
#include "mako-common/vulkan/pipeline_cache_file.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

using namespace vk::pipeline_cache_file;

namespace {
    int failures = 0;
    void expect(bool condition, const char* what) {
        if (!condition) {
            std::cerr << "pipeline cache file: " << what << '\n';
            failures++;
        }
    }
}

int main() {
    // A driver's cache data begins with its own header (length 32, version 1, vendor 0x1002, ...).
    std::vector<uint8_t> driver(4096);
    for (size_t i = 0; i < driver.size(); i++)
        driver[i] = static_cast<uint8_t>(i * 7 + 3);
    driver[0] = 32;
    driver[4] = 1;
    const auto file = encode(driver);
    expect(file.size() == headerSize + driver.size(), "the header is 24 bytes");
    expect(decode(file) == driver, "an intact file returns the driver data");

    auto flipped = file;
    flipped[headerSize + 1000] ^= 0x10;
    expect(!decode(flipped), "a changed byte is rejected");
    expect(!decode(std::span(file).first(file.size() - 1)), "a truncated file is rejected");
    expect(!decode(std::span(file).first(10)), "a file shorter than the header is rejected");
    auto longer = file;
    longer.push_back(0);
    expect(!decode(longer), "trailing bytes are rejected");
    expect(!decode(driver), "an earlier raw file is rejected");
    expect(!decode(std::vector<uint8_t>{}), "an empty file is rejected");
    expect(decode(encode({})) == std::vector<uint8_t>{}, "an empty cache round-trips");
    // A raw-format reader passes the whole file to the driver, whose header check sees MAKO's magic and ignores it.
    expect(file[0] == 'M' && file[1] == 'A', "the file starts with MAKO's magic");
    return failures == 0 ? 0 : 1;
}
