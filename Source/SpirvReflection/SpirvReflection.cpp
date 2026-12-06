#include <SpirvReflection/SpirvReflection.hpp>

#include <spirv_reflect.h>

#include <algorithm>
#include <format>
#include <ranges>
#include <utility>

namespace ShaderCompiler
{
    namespace
    {
        [[nodiscard]] std::string CopyString(const char* value)
        {
            return value ? value : "";
        }

        [[nodiscard]] ShaderStage ToShaderStage(const SpvReflectShaderStageFlagBits stage)
        {
            switch (stage)
            {
            case SPV_REFLECT_SHADER_STAGE_VERTEX_BIT: return ShaderStage::Vertex;
            case SPV_REFLECT_SHADER_STAGE_TESSELLATION_CONTROL_BIT: return ShaderStage::TessellationControl;
            case SPV_REFLECT_SHADER_STAGE_TESSELLATION_EVALUATION_BIT: return ShaderStage::TessellationEvaluation;
            case SPV_REFLECT_SHADER_STAGE_GEOMETRY_BIT: return ShaderStage::Geometry;
            case SPV_REFLECT_SHADER_STAGE_FRAGMENT_BIT: return ShaderStage::Fragment;
            case SPV_REFLECT_SHADER_STAGE_COMPUTE_BIT: return ShaderStage::Compute;
            case SPV_REFLECT_SHADER_STAGE_TASK_BIT_EXT: return ShaderStage::Task;
            case SPV_REFLECT_SHADER_STAGE_MESH_BIT_EXT: return ShaderStage::Mesh;
            case SPV_REFLECT_SHADER_STAGE_RAYGEN_BIT_KHR: return ShaderStage::RayGeneration;
            case SPV_REFLECT_SHADER_STAGE_ANY_HIT_BIT_KHR: return ShaderStage::AnyHit;
            case SPV_REFLECT_SHADER_STAGE_CLOSEST_HIT_BIT_KHR: return ShaderStage::ClosestHit;
            case SPV_REFLECT_SHADER_STAGE_MISS_BIT_KHR: return ShaderStage::Miss;
            case SPV_REFLECT_SHADER_STAGE_INTERSECTION_BIT_KHR: return ShaderStage::Intersection;
            case SPV_REFLECT_SHADER_STAGE_CALLABLE_BIT_KHR: return ShaderStage::Callable;
            default: return ShaderStage::Unknown;
            }
        }

        [[nodiscard]] SpirvDescriptorType ToDescriptorType(const SpvReflectDescriptorType type)
        {
            switch (type)
            {
            case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER: return SpirvDescriptorType::Sampler;
            case SPV_REFLECT_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER: return SpirvDescriptorType::CombinedImageSampler;
            case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE: return SpirvDescriptorType::SampledImage;
            case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_IMAGE: return SpirvDescriptorType::StorageImage;
            case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER: return SpirvDescriptorType::UniformTexelBuffer;
            case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER: return SpirvDescriptorType::StorageTexelBuffer;
            case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
            case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC:
                return SpirvDescriptorType::UniformBuffer;
            case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER:
            case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC:
                return SpirvDescriptorType::StorageBuffer;
            case SPV_REFLECT_DESCRIPTOR_TYPE_INPUT_ATTACHMENT: return SpirvDescriptorType::InputAttachment;
            case SPV_REFLECT_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR: return SpirvDescriptorType::AccelerationStructure;
            default: return SpirvDescriptorType::Unknown;
            }
        }

        [[nodiscard]] SpirvScalarType ToScalarType(
            const SpvReflectTypeDescription* description,
            const SpvReflectNumericTraits& numeric)
        {
            if (!description)
            {
                return SpirvScalarType::Unknown;
            }

            const auto flags = description->type_flags;
            if ((flags & SPV_REFLECT_TYPE_FLAG_BOOL) != 0)
            {
                return SpirvScalarType::Boolean;
            }
            if ((flags & SPV_REFLECT_TYPE_FLAG_FLOAT) != 0)
            {
                return SpirvScalarType::Float;
            }
            if ((flags & SPV_REFLECT_TYPE_FLAG_INT) != 0)
            {
                return numeric.scalar.signedness != 0
                    ? SpirvScalarType::SignedInteger
                    : SpirvScalarType::UnsignedInteger;
            }
            return SpirvScalarType::Unknown;
        }

        template <typename ArrayTraits>
        [[nodiscard]] std::vector<uint32_t> CopyArrayDimensions(const ArrayTraits& array)
        {
            return {array.dims, array.dims + array.dims_count};
        }

        [[nodiscard]] SpirvTypeShape MakeTypeShape(
            const SpvReflectTypeDescription* description,
            const SpvReflectNumericTraits& numeric,
            const SpvReflectArrayTraits& array)
        {
            SpirvTypeShape result;
            result.scalarType = ToScalarType(description, numeric);
            result.scalarWidth = numeric.scalar.width;
            result.vectorSize = std::max(numeric.vector.component_count, 1u);
            result.columns = std::max(numeric.matrix.column_count, 1u);
            result.arrayDimensions = CopyArrayDimensions(array);
            return result;
        }

        [[nodiscard]] SpirvBlockMember ConvertBlockMember(const SpvReflectBlockVariable& member)
        {
            SpirvBlockMember result;
            result.name = CopyString(member.name);
            result.offset = member.offset;
            result.absoluteOffset = member.absolute_offset;
            result.size = member.size;
            result.paddedSize = member.padded_size;
            result.arrayStride = member.array.stride;
            result.matrixStride = member.numeric.matrix.stride;
            result.type = MakeTypeShape(member.type_description, member.numeric, member.array);
            result.members.reserve(member.member_count);
            for (uint32_t index = 0; index < member.member_count; ++index)
            {
                result.members.push_back(ConvertBlockMember(member.members[index]));
            }
            return result;
        }

        [[nodiscard]] std::vector<SpirvBlockMember> ConvertBlockMembers(const SpvReflectBlockVariable& block)
        {
            std::vector<SpirvBlockMember> result;
            result.reserve(block.member_count);
            for (uint32_t index = 0; index < block.member_count; ++index)
            {
                result.push_back(ConvertBlockMember(block.members[index]));
            }
            return result;
        }

        // SPIRV-Reflect's value for a Location or Component decoration that is absent.
        constexpr uint32_t NoDecoration = UINT32_MAX;

        [[nodiscard]] uint32_t CountLocations(const SpvReflectTypeDescription& type)
        {
            uint32_t count = 0;
            if (type.member_count > 0)
            {
                for (uint32_t index = 0; index < type.member_count; ++index)
                {
                    count += CountLocations(type.members[index]);
                }
            }
            else
            {
                // 64-bit vectors with three or four components take two locations per column.
                const SpvReflectNumericTraits& numeric = type.traits.numeric;
                const bool wide = numeric.scalar.width == 64 && numeric.vector.component_count > 2;
                count = std::max(numeric.matrix.column_count, 1u) * (wide ? 2u : 1u);
            }
            for (uint32_t index = 0; index < type.traits.array.dims_count; ++index)
            {
                count *= type.traits.array.dims[index];
            }
            return count;
        }

        // Members of an interface block are flattened into "block.member" entries, named and typed from the
        // block's type description. The member SpvReflectInterfaceVariables carry no names, read undecorated
        // as location 0, component 0, built-in 0 (Position), and stay empty in arrayed blocks (gl_in[],
        // per-vertex inputs). A block with a Location of its own hands consecutive locations to its members;
        // otherwise glslang decorates every member itself.
        void AppendInterfaceVariable(
            const SpvReflectInterfaceVariable& variable,
            const SpvReflectTypeDescription* type,
            std::string name,
            const uint32_t location,
            const bool builtIn,
            std::vector<SpirvInterfaceVariable>& output)
        {
            if (type && type->member_count > 0)
            {
                static constexpr SpvReflectInterfaceVariable unparsedMember{.location = NoDecoration};
                uint32_t nextLocation = location;
                for (uint32_t index = 0; index < type->member_count; ++index)
                {
                    const SpvReflectTypeDescription& memberType = type->members[index];
                    const bool parsed = index < variable.member_count && variable.members[index].type_description;
                    const SpvReflectInterfaceVariable& member = parsed ? variable.members[index] : unparsedMember;
                    std::string memberName = CopyString(memberType.struct_member_name);
                    // Without parsed decorations the reserved gl_ prefix is what marks a built-in.
                    const bool memberBuiltIn = parsed
                        ? (member.decoration_flags & SPV_REFLECT_DECORATION_BUILT_IN) != 0
                        : memberName.starts_with("gl_");
                    if (!name.empty())
                    {
                        memberName = name + "." + memberName;
                    }
                    const uint32_t memberLocation = location != NoDecoration ? nextLocation : member.location;
                    AppendInterfaceVariable(
                        member, &memberType, std::move(memberName), memberLocation, memberBuiltIn, output);
                    if (location != NoDecoration)
                    {
                        nextLocation += CountLocations(memberType);
                    }
                }
                return;
            }

            SpirvInterfaceVariable result;
            result.name = std::move(name);
            result.builtIn = builtIn;
            result.location = builtIn ? NoDecoration : location;
            result.component = variable.component == NoDecoration ? 0 : variable.component;
            if (type)
            {
                result.type = MakeTypeShape(type, type->traits.numeric, type->traits.array);
            }
            output.push_back(std::move(result));
        }

        void AddReflectError(std::vector<ShaderDiagnostic>& diagnostics, const char* operation, SpvReflectResult result)
        {
            diagnostics.push_back({
                .severity = DiagnosticSeverity::Error,
                .message = std::format("SPIR-V reflection {} failed with code {}", operation, static_cast<int>(result))
            });
        }

        template <typename T, typename Enumerate>
        [[nodiscard]] bool EnumerateReflectObjects(
            const char* operation,
            Enumerate&& enumerate,
            std::vector<T*>& objects,
            std::vector<ShaderDiagnostic>& diagnostics)
        {
            uint32_t count = 0;
            SpvReflectResult result = enumerate(&count, nullptr);
            if (result != SPV_REFLECT_RESULT_SUCCESS)
            {
                AddReflectError(diagnostics, operation, result);
                return false;
            }

            objects.resize(count);
            if (count == 0)
            {
                return true;
            }

            result = enumerate(&count, objects.data());
            if (result != SPV_REFLECT_RESULT_SUCCESS)
            {
                AddReflectError(diagnostics, operation, result);
                return false;
            }
            objects.resize(count);
            return true;
        }
    }

    bool ReflectSpirv(
        const std::span<const uint32_t> spirv,
        SpirvReflection& reflection,
        std::vector<ShaderDiagnostic>& diagnostics)
    {
        reflection = {};
        if (spirv.empty())
        {
            diagnostics.push_back({DiagnosticSeverity::Error, "Cannot reflect empty SPIR-V"});
            return false;
        }

        SpvReflectShaderModule module{};
        const SpvReflectResult createResult = spvReflectCreateShaderModule(
            spirv.size_bytes(), spirv.data(), &module);
        if (createResult != SPV_REFLECT_RESULT_SUCCESS)
        {
            AddReflectError(diagnostics, "module creation", createResult);
            return false;
        }

        struct ModuleGuard
        {
            SpvReflectShaderModule* module;
            ~ModuleGuard() { spvReflectDestroyShaderModule(module); }
        } guard{&module};

        const char* entryPointName = module.entry_point_name ? module.entry_point_name : "main";
        const SpvReflectEntryPoint* entryPoint = spvReflectGetEntryPoint(&module, entryPointName);
        if (!entryPoint)
        {
            diagnostics.push_back({DiagnosticSeverity::Error, "SPIR-V entry point was not found"});
            return false;
        }

        reflection.stage = ToShaderStage(entryPoint->shader_stage);
        reflection.entryPoint = entryPointName;
        reflection.localSize = {
            .x = entryPoint->local_size.x,
            .y = entryPoint->local_size.y,
            .z = entryPoint->local_size.z
        };

        std::vector<SpvReflectDescriptorBinding*> descriptorBindings;
        if (!EnumerateReflectObjects<SpvReflectDescriptorBinding>(
                "descriptor enumeration",
                [&](uint32_t* count, SpvReflectDescriptorBinding** values) {
                    return spvReflectEnumerateEntryPointDescriptorBindings(&module, entryPointName, count, values);
                },
                descriptorBindings,
                diagnostics))
        {
            return false;
        }

        reflection.descriptorBindings.reserve(descriptorBindings.size());
        for (const SpvReflectDescriptorBinding* binding : descriptorBindings)
        {
            SpirvDescriptorBinding reflected;
            reflected.name = CopyString(binding->name);
            reflected.set = binding->set;
            reflected.binding = binding->binding;
            reflected.count = binding->count;
            reflected.blockSize = binding->block.size;
            reflected.blockPaddedSize = binding->block.padded_size;
            reflected.type = ToDescriptorType(binding->descriptor_type);
            reflected.arrayDimensions = CopyArrayDimensions(binding->array);
            reflected.runtimeArray = std::ranges::find(
                reflected.arrayDimensions, SPV_REFLECT_ARRAY_DIM_RUNTIME) != reflected.arrayDimensions.end();
            reflected.blockMembers = ConvertBlockMembers(binding->block);
            reflection.descriptorBindings.push_back(std::move(reflected));
        }
        std::ranges::sort(reflection.descriptorBindings, {}, [](const SpirvDescriptorBinding& binding) {
            return std::pair{binding.set, binding.binding};
        });

        std::vector<SpvReflectBlockVariable*> pushConstants;
        if (!EnumerateReflectObjects<SpvReflectBlockVariable>(
                "push constant enumeration",
                [&](uint32_t* count, SpvReflectBlockVariable** values) {
                    return spvReflectEnumerateEntryPointPushConstantBlocks(&module, entryPointName, count, values);
                },
                pushConstants,
                diagnostics))
        {
            return false;
        }

        reflection.pushConstants.reserve(pushConstants.size());
        for (const SpvReflectBlockVariable* block : pushConstants)
        {
            // SPIRV-Reflect measures a push-constant block's size from offset 0, not from its lowest member.
            reflection.pushConstants.push_back({
                .name = CopyString(block->name),
                .offset = block->offset,
                .size = block->size > block->offset ? block->size - block->offset : 0,
                .members = ConvertBlockMembers(*block)
            });
        }

        auto reflectInterface = [&](const char* operation, auto enumerate, std::vector<SpirvInterfaceVariable>& output) {
            std::vector<SpvReflectInterfaceVariable*> variables;
            if (!EnumerateReflectObjects<SpvReflectInterfaceVariable>(
                    operation, enumerate, variables, diagnostics))
            {
                return false;
            }
            for (const SpvReflectInterfaceVariable* variable : variables)
            {
                AppendInterfaceVariable(
                    *variable,
                    variable->type_description,
                    CopyString(variable->name),
                    variable->location,
                    (variable->decoration_flags & SPV_REFLECT_DECORATION_BUILT_IN) != 0,
                    output);
            }
            std::ranges::sort(output, {}, [](const SpirvInterfaceVariable& variable) {
                return std::pair{variable.location, variable.component};
            });
            return true;
        };

        if (!reflectInterface(
                "input interface enumeration",
                [&](uint32_t* count, SpvReflectInterfaceVariable** values) {
                    return spvReflectEnumerateEntryPointInputVariables(&module, entryPointName, count, values);
                },
                reflection.inputs) ||
            !reflectInterface(
                "output interface enumeration",
                [&](uint32_t* count, SpvReflectInterfaceVariable** values) {
                    return spvReflectEnumerateEntryPointOutputVariables(&module, entryPointName, count, values);
                },
                reflection.outputs))
        {
            return false;
        }

        return true;
    }
}
