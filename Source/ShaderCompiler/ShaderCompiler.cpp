#include <ShaderCompiler/ShaderCompiler.hpp>

#include <algorithm>
#include <cctype>
#include <format>
#include <iterator>
#include <ranges>
#include <utility>

namespace ShaderCompiler
{
    namespace
    {
        [[nodiscard]] bool HasErrors(const std::vector<ShaderDiagnostic>& diagnostics)
        {
            return std::ranges::any_of(diagnostics, [](const ShaderDiagnostic& diagnostic) {
                return diagnostic.severity == DiagnosticSeverity::Error;
            });
        }

        [[nodiscard]] bool HasBinaryData(const ShaderBinary& binary)
        {
            if (const auto* spirv = std::get_if<SpirvBinary>(&binary))
            {
                return !spirv->words.empty();
            }
            if (const auto* dxil = std::get_if<DxilBinary>(&binary))
            {
                return !dxil->bytes.empty();
            }
            return false;
        }
    }

    bool PreparedShaderSource::Succeeded() const
    {
        return !source.empty() && !HasErrors(diagnostics);
    }

    bool ShaderCompileResult::Succeeded() const
    {
        return HasBinaryData(binary) && !HasErrors(diagnostics);
    }

    SpirvBinary* ShaderCompileResult::GetSpirv()
    {
        return std::get_if<SpirvBinary>(&binary);
    }

    const SpirvBinary* ShaderCompileResult::GetSpirv() const
    {
        return std::get_if<SpirvBinary>(&binary);
    }

    DxilBinary* ShaderCompileResult::GetDxil()
    {
        return std::get_if<DxilBinary>(&binary);
    }

    const DxilBinary* ShaderCompileResult::GetDxil() const
    {
        return std::get_if<DxilBinary>(&binary);
    }

    ShaderCompileResult IShaderCompiler::Compile(const ShaderCompileRequest& request) const
    {
        ShaderCompileResult result;
        if (!Supports(request))
        {
            const ShaderCompilerIdentity identity = GetIdentity();
            result.diagnostics.push_back({
                DiagnosticSeverity::Error,
                std::format("Shader compiler '{}' does not support the requested language and output format", identity.name)
            });
            return result;
        }

        PreparedShaderSource prepared = PrepareSource(request);
        const bool sourceSucceeded = prepared.Succeeded();
        result.dependencies = std::move(prepared.dependencies);
        result.diagnostics = std::move(prepared.diagnostics);
        if (!sourceSucceeded)
        {
            return result;
        }

        ShaderCompileResult compiled = CompilePrepared(request, prepared);
        result.binary = std::move(compiled.binary);
        result.diagnostics.insert(
            result.diagnostics.end(),
            std::make_move_iterator(compiled.diagnostics.begin()),
            std::make_move_iterator(compiled.diagnostics.end()));
        return result;
    }

    ShaderStage InferShaderStage(const std::string_view path)
    {
        std::string lowerPath{path};
        std::ranges::transform(lowerPath, lowerPath.begin(), [](const unsigned char character) {
            return static_cast<char>(std::tolower(character));
        });

        const auto hasExtension = [&](const std::string_view extension) { return lowerPath.ends_with(extension); };
        if (hasExtension(".vert")) return ShaderStage::Vertex;
        if (hasExtension(".tesc")) return ShaderStage::TessellationControl;
        if (hasExtension(".tese")) return ShaderStage::TessellationEvaluation;
        if (hasExtension(".geom")) return ShaderStage::Geometry;
        if (hasExtension(".frag")) return ShaderStage::Fragment;
        if (hasExtension(".comp")) return ShaderStage::Compute;
        if (hasExtension(".task")) return ShaderStage::Task;
        if (hasExtension(".mesh")) return ShaderStage::Mesh;
        if (hasExtension(".rgen")) return ShaderStage::RayGeneration;
        if (hasExtension(".rahit")) return ShaderStage::AnyHit;
        if (hasExtension(".rchit")) return ShaderStage::ClosestHit;
        if (hasExtension(".rmiss")) return ShaderStage::Miss;
        if (hasExtension(".rint")) return ShaderStage::Intersection;
        if (hasExtension(".rcall")) return ShaderStage::Callable;
        return ShaderStage::Unknown;
    }
}
