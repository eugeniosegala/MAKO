/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "spirv_fp16.hpp"
#include "mako-common/helpers/errors.hpp"

#include <algorithm>

#ifdef MAKO_LSFG_FP16_CONVERSION
#include <spirv-tools/optimizer.hpp>
#include <spirv/unified1/spirv.hpp11>

#include <cstring>
#include <set>
#include <unordered_map>

namespace {
    struct ValueDependencies {
        spv::Op opcode;
        std::vector<uint32_t> inputs;
    };

    struct PrecisionDependencies {
        std::unordered_map<uint32_t, ValueDependencies> values;
        std::set<uint32_t> exact;
        std::vector<std::pair<uint32_t, uint32_t>> stores;
    };

    bool imageRead(const spv::Op opcode) {
        switch (opcode) {
            case spv::Op::OpImageSampleImplicitLod:
            case spv::Op::OpImageSampleExplicitLod:
            case spv::Op::OpImageSampleDrefImplicitLod:
            case spv::Op::OpImageSampleDrefExplicitLod:
            case spv::Op::OpImageSampleProjImplicitLod:
            case spv::Op::OpImageSampleProjExplicitLod:
            case spv::Op::OpImageSampleProjDrefImplicitLod:
            case spv::Op::OpImageSampleProjDrefExplicitLod:
            case spv::Op::OpImageFetch:
            case spv::Op::OpImageGather:
            case spv::Op::OpImageDrefGather:
            case spv::Op::OpImageRead:
                return true;
            default: return false;
        }
    }

    spv_result_t collectDependencies(void* user, const spv_parsed_instruction_t* inst) {
        auto& dependencies = *static_cast<PrecisionDependencies*>(user);
        const auto opcode = static_cast<spv::Op>(inst->opcode);
        ValueDependencies value{opcode, {}};
        if (opcode == spv::Op::OpStore)
            dependencies.stores.emplace_back(inst->words[1], inst->words[2]);
        for (uint16_t i = 0; i < inst->num_operands; ++i) {
            const auto& operand = inst->operands[i];
            if (operand.type != SPV_OPERAND_TYPE_ID) continue;
            const auto id = inst->words[operand.offset];
            value.inputs.push_back(id);
            // Sampling coordinates, LODs and offsets must not be rounded to
            // half before the image instruction expands them back to FP32.
            if ((imageRead(opcode) && operand.offset >= 4) ||
                    (opcode == spv::Op::OpImageWrite && operand.offset == 2) ||
                    opcode == spv::Op::OpBitcast)
                dependencies.exact.insert(id);
        }
        if (inst->result_id)
            dependencies.values.emplace(inst->result_id, std::move(value));
        return SPV_SUCCESS;
    }

    void preserveExactInputs(std::vector<uint32_t>& words, const std::string& sourceName) {
        PrecisionDependencies dependencies;
        const auto context = spvContextCreate(SPV_ENV_VULKAN_1_1);
        spv_diagnostic diagnostic = nullptr;
        const auto status = spvBinaryParse(context, &dependencies, words.data(), words.size(),
            nullptr, collectDependencies, &diagnostic);
        spvDiagnosticDestroy(diagnostic);
        spvContextDestroy(context);
        if (status != SPV_SUCCESS)
            throw ls::error(sourceName + ": FP16 dependency analysis failed");

        // Translated shaders can keep coordinates in private/function memory.
        // Following an OpLoad's pointer alone misses the arithmetic stored there.
        for (const auto [pointer, object] : dependencies.stores) {
            auto base = pointer;
            for (;;) {
                const auto value = dependencies.values.find(base);
                if (value == dependencies.values.end() || value->second.inputs.empty()) break;
                const auto opcode = value->second.opcode;
                if (opcode != spv::Op::OpAccessChain && opcode != spv::Op::OpInBoundsAccessChain &&
                        opcode != spv::Op::OpPtrAccessChain &&
                        opcode != spv::Op::OpInBoundsPtrAccessChain &&
                        opcode != spv::Op::OpCopyObject) break;
                base = value->second.inputs.front();
            }
            if (const auto value = dependencies.values.find(base); value != dependencies.values.end())
                value->second.inputs.push_back(object);
        }

        std::vector<uint32_t> pending(dependencies.exact.begin(), dependencies.exact.end());
        while (!pending.empty()) {
            const auto id = pending.back();
            pending.pop_back();
            const auto value = dependencies.values.find(id);
            if (value == dependencies.values.end() || imageRead(value->second.opcode)) continue;
            for (const auto input : value->second.inputs)
                if (dependencies.exact.insert(input).second) pending.push_back(input);
        }

        size_t output = 5;
        for (size_t index = 5; index < words.size();) {
            const auto count = words[index] >> 16;
            const auto opcode = static_cast<spv::Op>(words[index] & 0xffffU);
            if (!(opcode == spv::Op::OpDecorate && count == 3 &&
                    words[index + 2] == static_cast<uint32_t>(spv::Decoration::RelaxedPrecision) &&
                    dependencies.exact.contains(words[index + 1]))) {
                std::memmove(words.data() + output, words.data() + index, count * sizeof(uint32_t));
                output += count;
            }
            index += count;
        }
        words.resize(output);
    }

    /// vkd3d keeps shader registers in Private variables and copies them with
    /// OpCopyMemory and InBounds access chains, which SPIRV-Tools' private-to-
    /// local and SSA passes do not accept. Rewrite both into their plain
    /// equivalents so registers become SSA values; otherwise every half
    /// operation is wrapped in FP32 conversions and FP16 runs no faster.
    void makeRegistersPromotable(std::vector<uint32_t>& words) {
        std::unordered_map<uint32_t, uint32_t> pointee;
        std::unordered_map<uint32_t, uint32_t> resultType;
        for (size_t index = 5; index < words.size();) {
            const auto count = words[index] >> 16;
            const auto opcode = static_cast<spv::Op>(words[index] & 0xffffU);
            if (opcode == spv::Op::OpTypePointer && count >= 4)
                pointee[words[index + 1]] = words[index + 3];
            if ((opcode == spv::Op::OpVariable || opcode == spv::Op::OpAccessChain ||
                    opcode == spv::Op::OpInBoundsAccessChain) && count >= 3)
                resultType[words[index + 2]] = words[index + 1];
            index += count;
        }
        std::vector<uint32_t> output(words.begin(), words.begin() + 5);
        uint32_t bound = words[3];
        for (size_t index = 5; index < words.size();) {
            const auto count = words[index] >> 16;
            const auto opcode = static_cast<spv::Op>(words[index] & 0xffffU);
            if (opcode == spv::Op::OpInBoundsAccessChain) {
                output.push_back((count << 16U) | static_cast<uint32_t>(spv::Op::OpAccessChain));
                output.insert(output.end(), words.begin() + index + 1, words.begin() + index + count);
            } else if (opcode == spv::Op::OpCopyMemory && count == 3 &&
                    resultType.contains(words[index + 2]) &&
                    pointee.contains(resultType.at(words[index + 2]))) {
                const auto target = words[index + 1];
                const auto source = words[index + 2];
                const auto value = bound++;
                output.insert(output.end(), {
                    (4U << 16U) | static_cast<uint32_t>(spv::Op::OpLoad),
                    pointee.at(resultType.at(source)), value, source,
                    (3U << 16U) | static_cast<uint32_t>(spv::Op::OpStore), target, value});
            } else {
                output.insert(output.end(), words.begin() + index, words.begin() + index + count);
            }
            index += count;
        }
        output[3] = bound;
        words = std::move(output);
    }

    bool hasHalfArithmetic(const std::vector<uint32_t>& words) {
        std::set<uint32_t> halfTypes;
        for (size_t index = 5; index < words.size();) {
            const auto count = words[index] >> 16;
            const auto opcode = words[index] & 0xffffU;
            if (count == 3 && opcode == 22 && words[index + 2] == 16)
                halfTypes.insert(words[index + 1]); // OpTypeFloat
            if (count == 4 && opcode == 23 && halfTypes.contains(words[index + 2]))
                halfTypes.insert(words[index + 1]); // OpTypeVector
            // Arithmetic result types, excluding mere FP16 conversion/storage.
            if (count >= 4 && halfTypes.contains(words[index + 1]) &&
                    (opcode == 12 || opcode == 127 || opcode == 129 ||
                     opcode == 131 || opcode == 133 || opcode == 136 ||
                     opcode == 140 || opcode == 141 || opcode == 142 || opcode == 148))
                return true;
            index += count;
        }
        return false;
    }
}
#endif

bool mako::backend::detail::lsfgFp16ConversionAvailable() {
#ifdef MAKO_LSFG_FP16_CONVERSION
    return true;
#else
    return false;
#endif
}

namespace {
std::optional<std::vector<std::vector<uint8_t>>> splitImageWrites(
        const std::span<const uint8_t> source, const uint32_t groups) {
#ifdef MAKO_LSFG_FP16_CONVERSION
    const uint32_t perGroup = 4U / groups;
    if (source.size() < 5 * sizeof(uint32_t) || source.size() % sizeof(uint32_t) != 0)
        return std::nullopt;
    std::vector<uint32_t> words(source.size() / sizeof(uint32_t));
    std::memcpy(words.data(), source.data(), source.size());
    // Storage-image variables by output index (UAV registers map to 48-51).
    std::unordered_map<uint32_t, uint32_t> bindings;
    for (size_t i = 5; i < words.size();) {
        const uint32_t count = words[i] >> 16U;
        if (count == 0 || i + count > words.size()) return std::nullopt;
        const auto opcode = static_cast<spv::Op>(words[i] & 0xffffU);
        if (opcode == spv::Op::OpDecorate && count >= 4 &&
                words[i + 2] == static_cast<uint32_t>(spv::Decoration::Binding))
            bindings[words[i + 1]] = words[i + 3];
        // Reading an output would make the two halves depend on each other.
        if (opcode == spv::Op::OpImageRead || opcode == spv::Op::OpImageTexelPointer ||
                opcode == spv::Op::OpCopyObject)
            return std::nullopt;
        i += count;
    }
    std::unordered_map<uint32_t, uint32_t> outputOfVariable;
    for (const auto& [id, binding] : bindings)
        if (binding >= 48U && binding < 52U)
            outputOfVariable[id] = binding - 48U;
    if (outputOfVariable.size() != 4) return std::nullopt;
    std::unordered_map<uint32_t, uint32_t> outputOfLoad;
    std::array<size_t, 4> writes{};
    for (size_t i = 5; i < words.size();) {
        const uint32_t count = words[i] >> 16U;
        const auto opcode = static_cast<spv::Op>(words[i] & 0xffffU);
        if (opcode == spv::Op::OpLoad && count >= 4) {
            const auto found = outputOfVariable.find(words[i + 3]);
            if (found != outputOfVariable.end())
                outputOfLoad[words[i + 2]] = found->second;
        } else if (opcode == spv::Op::OpImageWrite) {
            const auto found = outputOfLoad.find(words[i + 1]);
            if (found == outputOfLoad.end()) return std::nullopt;
            ++writes[found->second];
        } else {
            // Only direct loads may reach an output, and a loaded handle may
            // only be written or queried: copying, storing, selecting or
            // passing either one is outside this analysis.
            const auto reaches = [&](const size_t first) {
                for (size_t k = first; k < count; ++k)
                    if (outputOfVariable.contains(words[i + k]) || outputOfLoad.contains(words[i + k]))
                        return true;
                return false;
            };
            switch (opcode) {
                case spv::Op::OpStore: case spv::Op::OpCopyMemory:
                case spv::Op::OpAccessChain: case spv::Op::OpInBoundsAccessChain:
                case spv::Op::OpPtrAccessChain: case spv::Op::OpFunctionCall:
                case spv::Op::OpPhi: case spv::Op::OpSelect:
                case spv::Op::OpCompositeConstruct:
                    if (reaches(1)) return std::nullopt;
                    break;
                default:
                    break;
            }
        }
        i += count;
    }
    if (!std::ranges::all_of(writes, [](const size_t n) { return n > 0; }))
        return std::nullopt;

    std::vector<std::vector<uint8_t>> result(groups);
    for (uint32_t group = 0; group < groups; ++group) {
        std::vector<uint32_t> kept(words.begin(), words.begin() + 5);
        for (size_t i = 5; i < words.size();) {
            const uint32_t count = words[i] >> 16U;
            const auto opcode = static_cast<spv::Op>(words[i] & 0xffffU);
            const bool otherWrite = opcode == spv::Op::OpImageWrite &&
                outputOfLoad.at(words[i + 1]) / perGroup != group;
            if (!otherWrite)
                kept.insert(kept.end(), words.begin() + static_cast<std::ptrdiff_t>(i),
                    words.begin() + static_cast<std::ptrdiff_t>(i + count));
            i += count;
        }
        spvtools::Optimizer optimizer(SPV_ENV_VULKAN_1_1);
        optimizer.SetMessageConsumer([](auto, const char*, const spv_position_t&, const char*) {});
        optimizer.RegisterPerformancePasses(true);
        spvtools::OptimizerOptions options;
        options.set_preserve_bindings(true);
        std::vector<uint32_t> optimized;
        if (!optimizer.Run(kept.data(), kept.size(), &optimized, options))
            return std::nullopt;
        // A remaining load of the other pair can only feed a size query,
        // which accesses no image memory.
        result[group].resize(optimized.size() * sizeof(uint32_t));
        std::memcpy(result[group].data(), optimized.data(), result[group].size());
    }
    return result;
#else
    static_cast<void>(source);
    static_cast<void>(groups);
    return std::nullopt;
#endif
}
}

std::optional<std::array<std::vector<uint8_t>, 2>>
mako::backend::detail::splitConvertedImageWrites(const std::span<const uint8_t> source) {
    auto halves = splitImageWrites(source, 2);
    if (!halves) return std::nullopt;
    return std::array<std::vector<uint8_t>, 2>{std::move(halves->at(0)), std::move(halves->at(1))};
}

std::optional<std::vector<std::vector<uint8_t>>>
mako::backend::detail::splitConvertedImageWritesPerOutput(const std::span<const uint8_t> source) {
    return splitImageWrites(source, 4);
}

mako::backend::detail::ConvertedFp16Shader
mako::backend::detail::convertLsfgShaderToFp16(
        const std::span<const uint8_t> source,
        const ShaderResourceContract& contract, const std::string& sourceName) {
#ifdef MAKO_LSFG_FP16_CONVERSION
    static_cast<void>(validateSpirvComputeShader(source, contract, sourceName));
    std::vector<uint32_t> words(source.size() / sizeof(uint32_t));
    std::memcpy(words.data(), source.data(), source.size());
    makeRegistersPromotable(words);
    spvtools::Optimizer optimizer(SPV_ENV_VULKAN_1_1);
    // Optimizer diagnostics can contain licensed instructions. Report only
    // the stage identifier, never a module fragment or a filesystem dump.
    optimizer.SetMessageConsumer([](auto, const char*, const spv_position_t&, const char*) {});
    optimizer.RegisterPass(spvtools::CreatePrivateToLocalPass());
    optimizer.RegisterPerformancePasses(true);
    optimizer.RegisterPass(spvtools::CreateRelaxFloatOpsPass());
    spvtools::OptimizerOptions options;
    options.set_preserve_bindings(true);
    std::vector<uint32_t> relaxed;
    if (!optimizer.Run(words.data(), words.size(), &relaxed, options))
        throw ls::error(sourceName + ": FP16 preparation failed validation");
    preserveExactInputs(relaxed, sourceName);
    spvtools::Optimizer converter(SPV_ENV_VULKAN_1_1);
    converter.SetMessageConsumer([](auto, const char*, const spv_position_t&, const char*) {});
    converter.RegisterPass(spvtools::CreateConvertRelaxedToHalfPass());
    // Fold constant conversions and clean up after the half rewrite.
    converter.RegisterPerformancePasses(true);
    std::vector<uint32_t> result;
    if (!converter.Run(relaxed.data(), relaxed.size(), &result, options))
        throw ls::error(sourceName + ": FP16 conversion failed validation");
    spvtools::SpirvTools validator(SPV_ENV_VULKAN_1_1);
    validator.SetMessageConsumer([](auto, const char*, const spv_position_t&, const char*) {});
    if (!validator.Validate(result))
        throw ls::error(sourceName + ": converted FP16 module failed validation");
    ConvertedFp16Shader converted{.bytes = std::vector<uint8_t>(result.size() * sizeof(uint32_t)),
        .hasHalfArithmetic = hasHalfArithmetic(result)};
    std::memcpy(converted.bytes.data(), result.data(), converted.bytes.size());
    static_cast<void>(validateSpirvComputeShader(converted.bytes, contract, sourceName));
    return converted;
#else
    static_cast<void>(source);
    static_cast<void>(contract);
    throw ls::error(sourceName + ": FP16 conversion is not built");
#endif
}
