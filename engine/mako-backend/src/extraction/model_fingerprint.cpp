/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "model_fingerprint.hpp"
#include "content_hash.hpp"
#include "model_resource_validation.hpp"
#include "model_resources.hpp"

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>

namespace {
    using namespace mako::backend;

    // Bump the prefix if the manifest layout below ever changes, so old
    // fingerprints in the tested record cannot match a different scheme.
    constexpr std::string_view manifestPrefix = "mako-lossless-model-fingerprint-v1\n";

    template<typename Integer>
    void appendLittleEndian(std::string& manifest, Integer value) {
        for (size_t byte = 0; byte < sizeof(Integer); ++byte)
            manifest.push_back(static_cast<char>((value >> (byte * 8U)) & 0xFFU));
    }

    // Canonical ID, payload size and payload digest, as in the archive layout
    // fingerprint. The canonical ID keeps a relocated table's identity stable.
    void appendStage(std::string& manifest, const DllResourceArchive& archive,
            const ModelResourceSelection& selection, const uint32_t canonicalId) {
        const auto& payload = selection.resource(archive, canonicalId);
        appendLittleEndian(manifest, canonicalId);
        appendLittleEndian(manifest, static_cast<uint64_t>(payload.size()));
        manifest += detail::sha256Hex(payload);
    }

    ModelFingerprint finish(const std::string_view lane, const std::string& manifest) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(manifest.data());
        return {.lane = std::string(lane),
            .sha256 = detail::sha256Hex(std::span<const uint8_t>(bytes, manifest.size()))};
    }
}

std::string_view mako::backend::lsfgLaneName(const LsfgLane lane) {
    switch (lane) {
        case LsfgLane::SpirvFp16: return "lsfg-spirv-fp16";
        case LsfgLane::Dxbc: return "lsfg-dxbc";
        case LsfgLane::SpirvFp32: break;
    }
    return "lsfg-spirv-fp32";
}

std::string_view mako::backend::ls1LaneName(const Ls1Mode mode) {
    return mode == Ls1Mode::Performance ? "ls1-performance" : "ls1-quality";
}

mako::backend::ModelFingerprint mako::backend::lsfgModelFingerprint(
        const DllResourceArchive& archive, const LsfgLane lane) {
    const bool dxbc = lane == LsfgLane::Dxbc;
    const bool fp16 = lane == LsfgLane::SpirvFp16;
    const auto selection = dxbc
        ? resolveLsfgDxbcModelResources(archive)
        : resolveLsfgModelResources(archive, fp16);
    std::string manifest(manifestPrefix);
    manifest += lsfgLaneName(lane);
    manifest.push_back('\n');
    for (const bool performance : {false, true})
        for (const auto& spec : detail::lsfgShaderSpecs(performance))
            appendStage(manifest, archive, selection, dxbc
                ? detail::lsfgDxbcResourceId(spec.logicalId, performance)
                : detail::lsfgResourceId(spec.logicalId, fp16, performance));
    return finish(lsfgLaneName(lane), manifest);
}

mako::backend::ModelFingerprint mako::backend::lsfg40ModelFingerprint(
        const DllResourceArchive& archive) {
    constexpr std::string_view lane = "lsfg-4.0-dxbc";
    const auto selection = resolveLsfg40ModelResources(archive);
    std::string manifest(manifestPrefix);
    manifest += lane;
    manifest.push_back('\n');
    for (const auto& spec : detail::lsfg40ShaderSpecs())
        appendStage(manifest, archive, selection, spec.resourceId);
    return finish(lane, manifest);
}

mako::backend::ModelFingerprint mako::backend::ls1ModelFingerprint(
        const DllResourceArchive& archive, const Ls1Mode mode) {
    const auto selection = resolveLs1ModelResources(archive, mode);
    std::string manifest(manifestPrefix);
    manifest += ls1LaneName(mode);
    manifest.push_back('\n');
    for (uint32_t variant = 0; variant < 5U; ++variant) {
        const auto spec = detail::ls1ModelSpec(mode, variant);
        appendStage(manifest, archive, selection, spec.reconstruction.resourceId);
        appendStage(manifest, archive, selection, spec.stage1.resourceId);
        if (spec.stage2) appendStage(manifest, archive, selection, spec.stage2->resourceId);
        if (spec.stage3) appendStage(manifest, archive, selection, spec.stage3->resourceId);
    }
    return finish(ls1LaneName(mode), manifest);
}

bool mako::backend::isTestedModel(const ModelFingerprint& fingerprint,
        const std::span<const detail::TestedLosslessModel> tested) {
    return std::ranges::any_of(tested, [&](const detail::TestedLosslessModel& entry) {
        return entry.lane == fingerprint.lane && entry.sha256 == fingerprint.sha256;
    });
}

bool mako::backend::ls1ShadersTested(const DllResourceArchive& archive, const Ls1Mode mode,
        const std::span<const detail::TestedLosslessModel> tested) {
    try {
        return isTestedModel(ls1ModelFingerprint(archive, mode), tested);
    } catch (const std::exception&) {
        return false;
    }
}
