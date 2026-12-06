/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <optional>
#include <tuple>
#include <utility>
#include <vulkan/vulkan_core.h>

namespace mako::layer {
    class SpatialCommandRecording {
    public:
        // Call only after the owning pass's completion fence is satisfied.
        // `lookupTableUpload` says whether the recording carries the SMAA
        // lookup-table upload, so a pass re-records without it once the
        // tables are resident.
        template<typename Record>
        void update(const VkImage application, const VkImage source,
                const bool lookupTableUpload, Record&& record) {
            const std::tuple key{application, source, lookupTableUpload};
            if (this->recordedKey == key)
                return;
            this->invalidate();
            std::forward<Record>(record)();
            this->recordedKey = key;
        }
        template<typename Record>
        void update(const VkImage application, const VkImage source, Record&& record) {
            this->update(application, source, false, std::forward<Record>(record));
        }
        void invalidate() noexcept { this->recordedKey.reset(); }
    private:
        std::optional<std::tuple<VkImage, VkImage, bool>> recordedKey;
    };
}
