/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "debug.hpp"
#include "mako-common/configuration/config.hpp"
#include "i18n.hpp"
#include "mako-backend/mako.hpp"
#include "mako-common/helpers/errors.hpp"
#include "mako-common/helpers/file_descriptors.hpp"
#include "mako-common/helpers/paths.hpp"
#include "mako-common/vulkan/buffer.hpp"
#include "mako-common/vulkan/command_buffer.hpp"
#include "mako-common/vulkan/image.hpp"
#include "mako-common/vulkan/timeline_semaphore.hpp"
#include "mako-common/vulkan/vulkan.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <vulkan/vulkan_core.h>

using namespace mako::cli;
using namespace mako::cli::debug;

namespace {
    /// uploads an image from a dds file
    void upload_image(const vk::Vulkan& vk,
            const vk::Image& image, const std::string& path,
            const i18n::Strings& text) {
        // read image bytecode
        std::ifstream file(path.data(), std::ios::binary | std::ios::ate);
        if (!file.is_open())
            throw ls::error(std::string{text.debug_image_open_failed});

        std::streamsize size = static_cast<std::streamsize>(file.tellg());
        size -= 124 + 4; // dds header and magic bytes

        std::vector<char> code(static_cast<size_t>(size));
        file.seekg(124 + 4, std::ios::beg);
        if (!file.read(code.data(), size))
            throw ls::error(std::string{text.debug_image_read_failed});

        file.close();

        // upload to image
        const vk::Buffer stagingbuf{vk, code.data(), code.size(),
            VK_BUFFER_USAGE_TRANSFER_SRC_BIT};

        const vk::CommandBuffer cmdbuf{vk};
        cmdbuf.begin(vk);
        cmdbuf.copyBufferToImage(vk, stagingbuf, image);
        cmdbuf.end(vk);

        const vk::TimelineSemaphore sema{vk, 0};
        cmdbuf.submit(vk);
    }
}

int debug::run(const Options& opts, const i18n::Language language) {
    const i18n::Strings& text = i18n::strings(language);
    try {
        // parse options
        if (opts.flow < 0.25F || opts.flow > 1.0F)
            throw ls::error(std::string{text.flow_scale_range});
        if (opts.multiplier < 2)
            throw ls::error(std::string{text.multiplier_minimum});
        if (opts.width <= 0 || opts.height <= 0)
            throw ls::error(std::string{text.dimensions_positive});
        const VkExtent2D extent{
            static_cast<uint32_t>(opts.width),
            static_cast<uint32_t>(opts.height)
        };
        if (!std::filesystem::exists(opts.path))
            throw ls::error(std::string{text.debug_path_missing} + opts.path.string());
        std::vector<std::filesystem::path> paths{};
        for (const auto& entry : std::filesystem::directory_iterator(opts.path))
            paths.push_back(entry.path());
        std::ranges::sort(paths, [&text](const std::filesystem::path& a, const std::filesystem::path& b) {
            auto fa = a.filename().string();
            auto fb = b.filename().string();

            auto norm_a = fa.find_first_of('.');
            if (norm_a == std::string::npos)
                throw ls::error(std::string{text.debug_filename_invalid} + fa);
            auto norm_b = fb.find_first_of('.');
            if (norm_b == std::string::npos)
                throw ls::error(std::string{text.debug_filename_invalid} + fb);

            return std::stoi(fa.substr(0, norm_a)) < std::stoi(fb.substr(0, norm_b));
        });

        // create instance
        const vk::Vulkan vk{
            "mako-debug", vk::version{2, 0, 0},
            "mako-debug-engine", vk::version{2, 0, 0},
            [opts, &text](const vk::VulkanInstanceFuncs fi,
                    const std::vector<VkPhysicalDevice>& devices) {
                if (!opts.gpu.has_value())
                    return devices.front();

                for (const VkPhysicalDevice& device : devices) {
                    VkPhysicalDeviceProperties2 props{
                        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2
                    };
                    fi.GetPhysicalDeviceProperties2(device, &props);

                    auto& properties = props.properties;
                    std::array<char, 256> devname = std::to_array(properties.deviceName);
                    devname.at(255) = '\0'; // ensure null-termination

                    if (std::string(devname.data()) == *opts.gpu)
                        return device;
                }

                throw ls::error(std::string{text.gpu_not_found} + *opts.gpu);
            }
        };

        std::array<int, 2> srcfds{-1, -1};
        ls::FileDescriptorScope sourceScope{srcfds};
        const vk::Image frame_0{vk,
            extent, VK_FORMAT_R8G8B8A8_UNORM,
            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
            std::nullopt, &srcfds[0]};
        const vk::Image frame_1{vk,
            extent, VK_FORMAT_R8G8B8A8_UNORM,
            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
            std::nullopt, &srcfds[1]};

        std::vector<vk::Image> destimgs{};
        std::vector<int> destfds(opts.multiplier - 1, -1);
        ls::FileDescriptorScope destinationScope{destfds};
        destimgs.reserve(destfds.size());
        for (int& fd : destfds) {
            destimgs.emplace_back(vk,
                extent, VK_FORMAT_R8G8B8A8_UNORM,
                VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                std::nullopt,
                &fd
            );
        }

        int syncfd{-1};
        ls::FileDescriptorScope syncScope{{&syncfd, 1}};
        const vk::TimelineSemaphore sync{vk, 0, std::nullopt, &syncfd};

        // initialize backend
        std::string dll{};
        if (opts.dll.has_value())
            dll = *opts.dll;
        else if (!ls::makoFgPackageOverride())
            dll = ls::findShaderDll();
        mako::backend::Instance mako{
            [opts](
                const std::string& gpu_name,
                std::pair<const std::string&, const std::string&>,
                const std::optional<std::string>&
            ) {
                return opts.gpu.value_or(gpu_name) == gpu_name;
            },
            dll, opts.allow_fp16, ls::makoFgPackageOverride(), std::nullopt,
            ls::lsfgModelFromEnvironment()
        };
        mako::backend::Context& mako_ctx = mako.openContext(
            (sourceScope.release(), std::pair{srcfds[0], srcfds[1]}),
            (destinationScope.release(), destfds),
            (syncScope.release(), syncfd), extent.width, extent.height,
            mako::backend::FrameEncoding::Sdr8,
            1.0F / opts.flow, opts.performance_mode, false, 1
        );

        // render destination images
        size_t idx{1};
        for (size_t j = 0; j < paths.size(); j++) {
            upload_image(vk,
                j % 2 == 0 ? frame_0 : frame_1,
                paths.at(j).string(), text
            );

            sync.signal(vk, idx++);
            mako.scheduleFrames(mako_ctx);

            for (size_t i = 0; i < destimgs.size(); i++) {
                auto success = sync.wait(vk, idx++);
                if (!success)
                    throw ls::error(std::string{text.frame_wait_failed});
            }
        }

        // deinitialize mako
        mako.closeContext(mako_ctx);
        return EXIT_SUCCESS;
    } catch (const std::exception& e) {
        std::cerr << text.error << e.what() << "\n";
        return EXIT_FAILURE;
    }
}
