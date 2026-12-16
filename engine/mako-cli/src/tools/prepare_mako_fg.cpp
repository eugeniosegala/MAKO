/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "prepare_mako_fg.hpp"
#include "prepare_record.hpp"
#include "image_transfer.hpp"
#include "mako-backend/device_identity.hpp"
#include "mako-backend/mako.hpp"
#include "mako-common/configuration/config.hpp"
#include "mako-common/helpers/errors.hpp"
#include "mako-common/helpers/file_descriptors.hpp"
#include "mako-common/helpers/paths.hpp"
#include "mako-common/quality/image_quality.hpp"
#include "mako-common/vulkan/image.hpp"
#include "mako-common/vulkan/timeline_semaphore.hpp"
#include "mako-common/vulkan/vulkan.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sched.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <vulkan/vulkan_core.h>

using namespace mako::cli;
using namespace mako::cli::prepare_mako_fg;
using mako::backend::FrameEncoding;

namespace {
    // A small 4× context: the shaders do not depend on the frame size, and batches of three generated frames also
    // build the thin-object stage. Balanced solves one pair in two and corrects the carried motion in between.
    constexpr VkExtent2D extent{640, 360};
    constexpr int outputs = 3;
    constexpr float inverseFlowScale = 1.0F / 0.8F;
    constexpr int batches = 4;

    // Each encoding exchanges a different image format, which selects different conversion shaders. The model
    // shaders are shared, so only SDR generates frames.
    constexpr std::array<std::pair<FrameEncoding, VkFormat>, 3> encodings{{
        {FrameEncoding::Sdr8, VK_FORMAT_R8G8B8A8_UNORM},
        {FrameEncoding::Hdr10PqPacked, VK_FORMAT_A2B10G10R10_UNORM_PACK32},
        {FrameEncoding::ScRgbLinear, VK_FORMAT_R16G16B16A16_SFLOAT},
    }};

    struct Step {
        vk::PhysicalDeviceIdentity gpu;
        bool fp16{};
    };

    void log(const std::string& text) {
        std::cerr << "MAKO Renderer: prepare-mako-fg " << text << '\n';
    }

    int64_t now() {
        return std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
    }

    double secondsSince(const std::chrono::steady_clock::time_point start) {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }

    // Unattended preparation yields to everything else. mako-fg-host inherits the scheduling class and priority.
    void lowerPriority() {
        sched_param parameter{};
        static_cast<void>(sched_setscheduler(0, SCHED_IDLE, &parameter));
        static_cast<void>(setpriority(PRIO_PROCESS, 0, 19));
        constexpr int ioprioWhoProcess = 1;
        constexpr int ioprioClassIdle = 3;
        constexpr int ioprioClassShift = 13;
        static_cast<void>(syscall(SYS_ioprio_set, ioprioWhoProcess, 0, ioprioClassIdle << ioprioClassShift));
    }

    // Held while preparing; the kernel releases it however the process ends. MAKO Decky and the Qt app take a shared
    // lock for a moment to tell a running preparation from an interrupted one, so retry before concluding that
    // another preparation holds it.
    int lockCache(const std::filesystem::path& folder, bool waitForWriter) {
        const int descriptor = open((folder / lockFile).c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (descriptor < 0)
            throw ls::error("Unable to open the MAKO FG shader cache lock");
        // An updater can replace the CLI and host while the previous installation
        // is preparing. The detached update job must run after that writer exits.
        const int flags = waitForWriter ? LOCK_EX : LOCK_EX | LOCK_NB;
        for (int attempt = 0; attempt < 10;) {
            if (flock(descriptor, flags) == 0)
                return descriptor;
            if (errno == EINTR)
                continue;
            if (waitForWriter || errno != EWOULDBLOCK) {
                close(descriptor);
                throw ls::error("Unable to lock the MAKO FG shader cache");
            }
            ++attempt;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        close(descriptor);
        return -1;
    }

    void save(const std::filesystem::path& folder, const Record& record) {
        const auto target = folder / recordFile;
        const auto temporary = folder / (std::string(recordFile) + ".tmp-" + std::to_string(getpid()));
        {
            std::ofstream file(temporary, std::ios::trunc);
            file << serialize(record);
            if (!file)
                throw ls::error("Unable to write " + temporary.string());
        }
        std::filesystem::rename(temporary, target);
    }

    std::string savedRecord(const std::filesystem::path& folder) {
        std::ifstream file(folder / recordFile);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    // Games choose a discrete GPU when there is one, so prepare every discrete GPU, else every integrated one.
    // Software renderers never run MAKO FG.
    std::vector<vk::PhysicalDeviceIdentity> gameGpus(const std::vector<vk::PhysicalDeviceIdentity>& gpus) {
        for (const auto type : {VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU,
                VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU}) {
            std::vector<vk::PhysicalDeviceIdentity> selected;
            std::ranges::copy_if(gpus, std::back_inserter(selected),
                [type](const auto& gpu) { return gpu.type == type; });
            if (!selected.empty())
                return selected;
        }
        return {};
    }

    std::string gpuText(const vk::PhysicalDeviceIdentity& gpu) {
        std::ostringstream text;
        text << mako::backend::deviceIdText(gpu.vendorId) << ':' << mako::backend::deviceIdText(gpu.deviceId)
             << ':' << gpu.driverVersion << ':' << std::hex << std::setfill('0');
        for (const uint8_t byte : gpu.pipelineCacheUuid)
            text << std::setw(2) << static_cast<unsigned>(byte);
        text << ':' << gpu.name;
        return text.str();
    }

    // Everything that decides the compiled shaders and where they go: the installed program and model, each GPU's
    // driver build, the Renderer that starts the program, and the variants this tool compiles.
    std::string identityOf(const std::filesystem::path& folder, const std::string& install,
            const std::vector<vk::PhysicalDeviceIdentity>& gpus) {
        std::string identity = "schema=" + std::to_string(recordSchema) +
            ";renderer=" MAKO_BUILD_VERSION "+" MAKO_BUILD_FINGERPRINT ";cache=" + folder.string() +
            ";install=" + install + ";gpus=";
        for (const auto& gpu : gpus)
            identity += gpuText(gpu) + ",";
        return identity + ";precisions=fp16,fp32;encodings=sdr-8-bit,hdr10-pq-packed,scrgb-linear"
            ";motion-boost=sdr-8-bit,scrgb-linear";
    }

    void openContext(const vk::Vulkan& vk, mako::backend::Instance& backend,
            const FrameEncoding encoding, const VkFormat format, const bool generate) {
        std::array<int, 2> sourceFds{-1, -1};
        ls::FileDescriptorScope sourceScope{sourceFds};
        const vk::Image previous{vk, extent, format,
            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, std::nullopt, &sourceFds[0]};
        const vk::Image current{vk, extent, format,
            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, std::nullopt, &sourceFds[1]};
        std::vector<vk::Image> destinations;
        std::vector<int> destinationFds(outputs, -1);
        ls::FileDescriptorScope destinationScope{destinationFds};
        destinations.reserve(destinationFds.size());
        for (int& fd : destinationFds)
            destinations.emplace_back(vk, extent, format,
                VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, std::nullopt, &fd);
        int syncFd{-1};
        ls::FileDescriptorScope syncScope{{&syncFd, 1}};
        const vk::TimelineSemaphore sync{vk, 0, std::nullopt, &syncFd};

        auto& context = backend.openContext(
            (sourceScope.release(), std::pair{sourceFds[0], sourceFds[1]}),
            (destinationScope.release(), destinationFds),
            (syncScope.release(), syncFd), extent.width, extent.height,
            encoding, inverseFlowScale, false, false, ls::makoFgMotionPeriod(ls::MakoFgMode::Balanced));
        // Opening the context builds Off. The first schedule builds the single
        // enabled pipeline synchronously. Both HDR encodings use the same internal
        // format, so one history-only schedule covers them without rendering HDR.
        if (encoding == FrameEncoding::Sdr8 || encoding == FrameEncoding::ScRgbLinear) {
            backend.setFrameInput(context, {.motionBoost = static_cast<uint32_t>(ls::FgMotionBoost::Extreme)});
            if (!generate) {
                sync.signal(vk, 1);
                backend.scheduleFrameHistory(context);
            }
        }
        if (generate) {
            const auto scene = mako::quality::makeImageQualityRegressionScene(
                mako::quality::QualitySceneKind::Traffic, extent.width, extent.height, 0.0F, 1.0F, 0.5F);
            images::uploadImage(vk, previous, scene.previous);
            images::uploadImage(vk, current, scene.current);
            uint64_t timeline{1};
            for (int batch = 0; batch < batches; ++batch) {
                sync.signal(vk, timeline++);
                backend.scheduleFrames(context);
                for (int i = 0; i < outputs; ++i)
                    if (!sync.wait(vk, timeline++))
                        throw ls::error("MAKO FG did not finish a generated frame");
            }
        }
        backend.closeContext(context);
    }

    void prepare(const Step& step) {
        const auto vendor = mako::backend::deviceIdText(step.gpu.vendorId);
        const auto device = mako::backend::deviceIdText(step.gpu.deviceId);
        const vk::Vulkan vk{
            "mako-prepare", vk::version{1, 0, 0},
            "mako-prepare-engine", vk::version{1, 0, 0},
            [&step](const vk::VulkanInstanceFuncs functions, const std::vector<VkPhysicalDevice>& devices) {
                for (const VkPhysicalDevice candidate : devices) {
                    VkPhysicalDeviceProperties properties{};
                    functions.GetPhysicalDeviceProperties(candidate, &properties);
                    if (properties.vendorID == step.gpu.vendorId && properties.deviceID == step.gpu.deviceId &&
                            std::equal(step.gpu.pipelineCacheUuid.begin(), step.gpu.pipelineCacheUuid.end(),
                                properties.pipelineCacheUUID))
                        return candidate;
                }
                throw ls::error("The GPU is no longer available: " + step.gpu.name);
            }
        };
        mako::backend::Instance backend{
            [&](const std::string& name, std::pair<const std::string&, const std::string&> ids,
                    const std::optional<std::string>&) {
                return name == step.gpu.name && ids.first == vendor && ids.second == device;
            },
            "", step.fp16, ls::makoFgPackagePath()
        };
        for (const auto& [encoding, format] : encodings) {
            if (encoding == FrameEncoding::Hdr10PqPacked && !backend.supportsPackedHdr10Transport())
                continue;
            openContext(vk, backend, encoding, format, encoding == FrameEncoding::Sdr8);
        }
    }
}

int prepare_mako_fg::run(const Options& opts) {
    if (opts.background)
        lowerPriority();
    const auto folder = ls::makoFgShaderCachePath();
    std::error_code problem;
    if (!folder || (std::filesystem::create_directories(*folder, problem), problem)) {
        log("operation=unavailable reason=no-cache-folder");
        std::cerr << "error: MAKO FG needs HOME or XDG_CACHE_HOME to name a writable cache folder\n";
        return 2;
    }
    try {
        if (lockCache(*folder, opts.force && opts.background) < 0) {
            log("operation=skipped reason=already-preparing");
            return 0;
        }
        Record record{.state = "preparing", .startedAt = now()};
        const auto started = std::chrono::steady_clock::now();
        std::vector<vk::PhysicalDeviceIdentity> gpus;
        try {
            const auto install = mako::backend::makoFgInstallIdentity();
            gpus = gameGpus(vk::listPhysicalDevices());
            if (gpus.empty())
                throw ls::error("No GPU can run MAKO FG");
            record.identity = identityOf(*folder, install, gpus);
        } catch (const std::exception& error) {
            record.state = "unavailable";
            record.error = error.what();
            record.finishedAt = now();
            save(*folder, record);
            log("operation=unavailable reason=" + std::string(error.what()));
            return 2;
        }
        if (!opts.force && preparedFor(savedRecord(*folder), record.identity)) {
            log("operation=ready cached=1");
            return 0;
        }

        std::vector<Step> steps;
        for (const auto& gpu : gpus)
            for (const bool fp16 : {true, false})
                steps.push_back({gpu, fp16});
        record.totalSteps = static_cast<unsigned>(steps.size());
        save(*folder, record);
        log("operation=start steps=" + std::to_string(steps.size()) + " cache=" + folder->string());

        std::optional<std::string> failure;
        for (const auto& step : steps) {
            const auto stepStarted = std::chrono::steady_clock::now();
            const std::string label = "gpu=\"" + step.gpu.name + "\" precision=" + (step.fp16 ? "fp16" : "fp32");
            try {
                prepare(step);
                std::ostringstream seconds;
                seconds << std::fixed << std::setprecision(1) << secondsSince(stepStarted);
                log("operation=step " + label + " seconds=" + seconds.str());
            } catch (const std::exception& error) {
                if (!failure)
                    failure = step.gpu.name + " (" + (step.fp16 ? "FP16" : "FP32") + "): " + error.what();
                log("operation=step-failed " + label + " error=\"" + error.what() + "\"");
            }
            record.completedSteps++;
            save(*folder, record);
        }
        record.state = failure ? "failed" : "ready";
        record.error = failure;
        record.finishedAt = now();
        record.seconds = secondsSince(started);
        save(*folder, record);
        std::ostringstream seconds;
        seconds << std::fixed << std::setprecision(1) << *record.seconds;
        log("operation=" + record.state + " seconds=" + seconds.str());
        return failure ? 1 : 0;
    } catch (const std::exception& error) {
        log("operation=failed error=\"" + std::string(error.what()) + "\"");
        return 1;
    }
}
