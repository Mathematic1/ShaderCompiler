#pragma once

#include <ShaderCompiler/ShaderCompiler.hpp>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace ShaderCompiler
{
    enum class SpirvDescriptorType : uint8_t
    {
        Unknown,
        Sampler,
        CombinedImageSampler,
        SampledImage,
        StorageImage,
        UniformTexelBuffer,
        StorageTexelBuffer,
        UniformBuffer,
        StorageBuffer,
        InputAttachment,
        AccelerationStructure
    };

    enum class SpirvScalarType : uint8_t
    {
        Unknown,
        Boolean,
        SignedInteger,
        UnsignedInteger,
        Float
    };

    struct SpirvTypeShape
    {
        SpirvScalarType scalarType = SpirvScalarType::Unknown;
        uint32_t scalarWidth = 0;
        uint32_t vectorSize = 1;
        uint32_t columns = 1;
        std::vector<uint32_t> arrayDimensions; // 0 for a runtime array
    };

    struct SpirvBlockMember
    {
        std::string name;
        uint32_t offset = 0;
        uint32_t absoluteOffset = 0; // 0 inside an array of structs: use offset and the array's stride there
        uint32_t size = 0;
        uint32_t paddedSize = 0;
        uint32_t arrayStride = 0;
        uint32_t matrixStride = 0;
        SpirvTypeShape type;
        std::vector<SpirvBlockMember> members;
    };

    struct SpirvDescriptorBinding
    {
        std::string name;
        uint32_t set = 0;
        uint32_t binding = 0;
        uint32_t count = 1;
        uint32_t blockSize = 0;
        uint32_t blockPaddedSize = 0;
        SpirvDescriptorType type = SpirvDescriptorType::Unknown;
        bool runtimeArray = false;
        std::vector<uint32_t> arrayDimensions;
        std::vector<SpirvBlockMember> blockMembers;
    };

    struct SpirvPushConstantBlock
    {
        std::string name;
        uint32_t offset = 0;
        uint32_t size = 0; // Bytes from offset, like VkPushConstantRange::size
        std::vector<SpirvBlockMember> members;
    };

    struct SpirvInterfaceVariable
    {
        std::string name;
        uint32_t location = 0; // UINT32_MAX for built-ins
        uint32_t component = 0;
        bool builtIn = false;
        SpirvTypeShape type;
    };

    struct SpirvLocalSize
    {
        uint32_t x = 1;
        uint32_t y = 1;
        uint32_t z = 1;
    };

    struct SpirvReflection
    {
        ShaderStage stage = ShaderStage::Unknown;
        std::string entryPoint;
        std::vector<SpirvDescriptorBinding> descriptorBindings;
        std::vector<SpirvPushConstantBlock> pushConstants;
        std::vector<SpirvInterfaceVariable> inputs;
        std::vector<SpirvInterfaceVariable> outputs;
        SpirvLocalSize localSize;
    };

    [[nodiscard]] bool ReflectSpirv(
        std::span<const uint32_t> spirv,
        SpirvReflection& reflection,
        std::vector<ShaderDiagnostic>& diagnostics);
}
