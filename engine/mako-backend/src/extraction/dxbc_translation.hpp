/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "model_resource_validation.hpp"
#include "mako-common/helpers/errors.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace mako::backend::detail {

    /// No usable libvkd3d-shader was found. This is a problem with the system,
    /// not with the DLL's shaders, so a different Lossless Scaling build
    /// cannot fix it.
    class TranslatorUnavailable : public ls::error {
    public:
        using ls::error::error;
    };

    /// Every Steam Linux Runtime copy of libvkd3d-shader, in the order the
    /// translator tries them: the DLL's own Steam library, each Steam
    /// installation, then the libraries their libraryfolders.vdf lists. The
    /// translator stops at the first that loads. Never throws.
    [[nodiscard]] std::vector<std::filesystem::path> steamRuntimeTranslatorCandidates(
        const std::filesystem::path& shaderDllPath);

    /// Shared, dynamically loaded vkd3d-shader boundary for licensed models.
    /// Translation and library discovery are setup-only; no payload is saved.
    class DxbcShaderTranslator {
    public:
        explicit DxbcShaderTranslator(const std::filesystem::path& dll);
        [[nodiscard]] const std::string& path() const;
        [[nodiscard]] std::vector<uint8_t> translate(
            const std::vector<uint8_t>& dxbc,
            const ShaderResourceContract& contract,
            uint32_t storageImageFormat, const std::string& sourceName,
            bool requireFp32 = false) const;
        /// Map registers with `binding` but validate the declared interface
        /// against `required`: a shader that uses only a later sampler slot
        /// keeps its register numbers without declaring the earlier ones.
        [[nodiscard]] std::vector<uint8_t> translate(
            const std::vector<uint8_t>& dxbc,
            const ShaderResourceContract& binding,
            const ShaderResourceContract& required,
            uint32_t storageImageFormat, const std::string& sourceName,
            bool requireFp32) const;
    private:
        struct Impl;
        std::shared_ptr<const Impl> impl;
    };

}
