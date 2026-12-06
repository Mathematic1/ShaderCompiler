#pragma once

#include <ShaderCompiler/ShaderCompiler.hpp>

#include <glslang/Include/glslang_c_interface.h>
#include <vulkan/vulkan.h>

#include <string>
#include <string_view>
#include <vector>

namespace ShaderCompiler
{
    class GlslangCompiler final : public IShaderCompiler
    {
    public:
        [[nodiscard]] ShaderCompilerIdentity GetIdentity() const override;
        [[nodiscard]] bool Supports(const ShaderCompileRequest& request) const override;
        [[nodiscard]] PreparedShaderSource PrepareSource(const ShaderCompileRequest& request) const override;
        [[nodiscard]] ShaderCompileResult CompilePrepared(
            const ShaderCompileRequest& request,
            const PreparedShaderSource& source) const override;
    };
}

namespace ShaderCompiler::Vulkan
{
    struct ShaderCompilerDesc {
        std::string_view entryFile;
        std::vector<std::string> includeDirs;
        std::vector<std::string> defines;
    };

    void initializeGlslang();
    VkShaderStageFlagBits glslangShaderStageToVulkan(glslang_stage_t sh);
    glslang_stage_t glslangShaderStageFromFileName(const char* fileName);
    size_t compileShaderFile(const ShaderCompilerDesc &desc, std::vector<unsigned int> &SPIRV, bool debug = false);
    size_t compileShaderSource(
        glslang_stage_t stage, const char *source, std::vector<unsigned int> &SPIRV, bool debug = false
    );
}
