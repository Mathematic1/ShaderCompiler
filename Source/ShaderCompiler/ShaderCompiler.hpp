#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace ShaderCompiler
{
    enum class ShaderLanguage : uint8_t
    {
        Glsl,
        Hlsl
    };

    enum class ShaderBinaryFormat : uint8_t
    {
        Spirv,
        Dxil
    };

    enum class ShaderStage : uint8_t
    {
        Unknown,
        Vertex,
        TessellationControl,
        TessellationEvaluation,
        Geometry,
        Fragment,
        Compute,
        Task,
        Mesh,
        RayGeneration,
        AnyHit,
        ClosestHit,
        Miss,
        Intersection,
        Callable
    };

    enum class DiagnosticSeverity : uint8_t
    {
        Info,
        Warning,
        Error
    };

    struct ShaderDiagnostic
    {
        DiagnosticSeverity severity = DiagnosticSeverity::Error;
        std::string message;
    };

    struct ShaderCompilerIdentity
    {
        std::string name;
        std::string version;
    };

    struct VirtualShaderInclude
    {
        std::string name;
        std::string source;
    };

    struct ShaderCompileRequest
    {
        std::string sourcePath;
        std::string source;
        ShaderLanguage language = ShaderLanguage::Glsl;
        ShaderBinaryFormat outputFormat = ShaderBinaryFormat::Spirv;
        ShaderStage stage = ShaderStage::Unknown;
        std::string entryPoint = "main";
        std::vector<std::string> includeDirectories;
        std::vector<std::string> defines;
        std::vector<VirtualShaderInclude> virtualIncludes;
        bool debugInfo = false;
    };

    struct PreparedShaderSource
    {
        std::string source;
        std::vector<std::string> dependencies;
        std::vector<ShaderDiagnostic> diagnostics;

        [[nodiscard]] bool Succeeded() const;
    };

    struct SpirvBinary
    {
        std::vector<uint32_t> words;
    };

    struct DxilBinary
    {
        std::vector<uint8_t> bytes;
    };

    using ShaderBinary = std::variant<std::monostate, SpirvBinary, DxilBinary>;

    struct ShaderCompileResult
    {
        ShaderBinary binary;
        std::vector<ShaderDiagnostic> diagnostics;
        std::vector<std::string> dependencies;

        [[nodiscard]] bool Succeeded() const;
        [[nodiscard]] SpirvBinary* GetSpirv();
        [[nodiscard]] const SpirvBinary* GetSpirv() const;
        [[nodiscard]] DxilBinary* GetDxil();
        [[nodiscard]] const DxilBinary* GetDxil() const;
    };

    class IShaderCompiler
    {
    public:
        virtual ~IShaderCompiler() = default;

        [[nodiscard]] virtual ShaderCompilerIdentity GetIdentity() const = 0;
        [[nodiscard]] virtual bool Supports(const ShaderCompileRequest& request) const = 0;
        [[nodiscard]] virtual PreparedShaderSource PrepareSource(const ShaderCompileRequest& request) const = 0;
        [[nodiscard]] virtual ShaderCompileResult CompilePrepared(
            const ShaderCompileRequest& request,
            const PreparedShaderSource& source) const = 0;

        [[nodiscard]] ShaderCompileResult Compile(const ShaderCompileRequest& request) const;
    };

    [[nodiscard]] ShaderStage InferShaderStage(std::string_view path);
}
