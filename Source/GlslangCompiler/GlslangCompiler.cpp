#include <GlslangCompiler/GlslangCompiler.hpp>

#include <ShaderUtils/ShaderUtils.hpp>

#include <glslang/Public/resource_limits_c.h>

#include <algorithm>
#include <format>
#include <cstdio>
#include <memory>
#include <mutex>
#include <utility>

namespace ShaderCompiler
{
    namespace
    {
        void EnsureGlslangInitialized()
        {
            static std::once_flag initialized;
            std::call_once(initialized, [] { glslang_initialize_process(); });
        }

        [[nodiscard]] glslang_stage_t ToGlslangStage(const ShaderStage stage)
        {
            switch (stage)
            {
            case ShaderStage::Vertex: return GLSLANG_STAGE_VERTEX;
            case ShaderStage::TessellationControl: return GLSLANG_STAGE_TESSCONTROL;
            case ShaderStage::TessellationEvaluation: return GLSLANG_STAGE_TESSEVALUATION;
            case ShaderStage::Geometry: return GLSLANG_STAGE_GEOMETRY;
            case ShaderStage::Fragment: return GLSLANG_STAGE_FRAGMENT;
            case ShaderStage::Compute: return GLSLANG_STAGE_COMPUTE;
            case ShaderStage::Task: return GLSLANG_STAGE_TASK;
            case ShaderStage::Mesh: return GLSLANG_STAGE_MESH;
            case ShaderStage::RayGeneration: return GLSLANG_STAGE_RAYGEN;
            case ShaderStage::AnyHit: return GLSLANG_STAGE_ANYHIT;
            case ShaderStage::ClosestHit: return GLSLANG_STAGE_CLOSESTHIT;
            case ShaderStage::Miss: return GLSLANG_STAGE_MISS;
            case ShaderStage::Intersection: return GLSLANG_STAGE_INTERSECT;
            case ShaderStage::Callable: return GLSLANG_STAGE_CALLABLE;
            default: return GLSLANG_STAGE_COUNT;
            }
        }

        [[nodiscard]] ShaderStage ToShaderStage(const glslang_stage_t stage)
        {
            switch (stage)
            {
            case GLSLANG_STAGE_VERTEX: return ShaderStage::Vertex;
            case GLSLANG_STAGE_TESSCONTROL: return ShaderStage::TessellationControl;
            case GLSLANG_STAGE_TESSEVALUATION: return ShaderStage::TessellationEvaluation;
            case GLSLANG_STAGE_GEOMETRY: return ShaderStage::Geometry;
            case GLSLANG_STAGE_FRAGMENT: return ShaderStage::Fragment;
            case GLSLANG_STAGE_COMPUTE: return ShaderStage::Compute;
            case GLSLANG_STAGE_TASK: return ShaderStage::Task;
            case GLSLANG_STAGE_MESH: return ShaderStage::Mesh;
            case GLSLANG_STAGE_RAYGEN: return ShaderStage::RayGeneration;
            case GLSLANG_STAGE_ANYHIT: return ShaderStage::AnyHit;
            case GLSLANG_STAGE_CLOSESTHIT: return ShaderStage::ClosestHit;
            case GLSLANG_STAGE_MISS: return ShaderStage::Miss;
            case GLSLANG_STAGE_INTERSECT: return ShaderStage::Intersection;
            case GLSLANG_STAGE_CALLABLE: return ShaderStage::Callable;
            default: return ShaderStage::Unknown;
            }
        }

        void AddLog(
            std::vector<ShaderDiagnostic>& diagnostics,
            const DiagnosticSeverity severity,
            const std::string_view prefix,
            const char* log)
        {
            if (!log || *log == '\0')
            {
                return;
            }

            std::string message{prefix};
            if (!message.empty())
            {
                message += ": ";
            }
            message += log;
            diagnostics.push_back({severity, std::move(message)});
        }

        // The lines of a glslang log without repetitions: the preprocessing and the parsing pass both report
        // a directive, so its warning is in the shader's log twice.
        [[nodiscard]] std::string UniqueLines(const char* log)
        {
            const std::string_view text{log ? log : ""};
            std::vector<std::string_view> lines;
            std::string result;
            for (size_t begin = 0; begin < text.size();)
            {
                const size_t end = std::min(text.find('\n', begin), text.size());
                const std::string_view line = text.substr(begin, end - begin);
                if (!line.empty() && std::ranges::find(lines, line) == lines.end())
                {
                    lines.push_back(line);
                    result += line;
                    result.push_back('\n');
                }
                begin = end + 1;
            }
            return result;
        }

        [[nodiscard]] bool CompileSource(
            const ShaderStage stage,
            const std::string& source,
            const bool debugInfo,
            std::vector<uint32_t>& spirv,
            std::vector<ShaderDiagnostic>& diagnostics)
        {
            EnsureGlslangInitialized();
            const glslang_stage_t glslangStage = ToGlslangStage(stage);
            if (glslangStage == GLSLANG_STAGE_COUNT)
            {
                diagnostics.push_back({DiagnosticSeverity::Error, "Shader stage is not specified or unsupported"});
                return false;
            }

            const glslang_input_t input{
                GLSLANG_SOURCE_GLSL,
                glslangStage,
                GLSLANG_CLIENT_VULKAN,
                GLSLANG_TARGET_VULKAN_1_1,
                GLSLANG_TARGET_SPV,
                GLSLANG_TARGET_SPV_1_3,
                source.c_str(),
                100,
                GLSLANG_NO_PROFILE,
                false,
                false,
                GLSLANG_MSG_DEFAULT_BIT,
                static_cast<const glslang_resource_t*>(glslang_default_resource())
            };

            using ShaderPtr = std::unique_ptr<glslang_shader_t, decltype(&glslang_shader_delete)>;
            using ProgramPtr = std::unique_ptr<glslang_program_t, decltype(&glslang_program_delete)>;

            ShaderPtr shader{glslang_shader_create(&input), glslang_shader_delete};
            if (!shader)
            {
                diagnostics.push_back({DiagnosticSeverity::Error, "glslang failed to create a shader"});
                return false;
            }

            if (!glslang_shader_preprocess(shader.get(), &input))
            {
                AddLog(diagnostics, DiagnosticSeverity::Error, "GLSL preprocessing failed", glslang_shader_get_info_log(shader.get()));
                AddLog(diagnostics, DiagnosticSeverity::Error, "GLSL preprocessing details", glslang_shader_get_info_debug_log(shader.get()));
                return false;
            }

            if (!glslang_shader_parse(shader.get(), &input))
            {
                AddLog(diagnostics, DiagnosticSeverity::Error, "GLSL parsing failed", glslang_shader_get_info_log(shader.get()));
                AddLog(diagnostics, DiagnosticSeverity::Error, "GLSL parsing details", glslang_shader_get_info_debug_log(shader.get()));
                return false;
            }
            // The warnings of a shader that compiles are in the same log; nothing else would report them.
            AddLog(
                diagnostics,
                DiagnosticSeverity::Warning,
                "GLSL warnings",
                UniqueLines(glslang_shader_get_info_log(shader.get())).c_str());

            ProgramPtr program{glslang_program_create(), glslang_program_delete};
            if (!program)
            {
                diagnostics.push_back({DiagnosticSeverity::Error, "glslang failed to create a program"});
                return false;
            }
            glslang_program_add_shader(program.get(), shader.get());

            if (!glslang_program_link(program.get(), GLSLANG_MSG_SPV_RULES_BIT | GLSLANG_MSG_VULKAN_RULES_BIT))
            {
                AddLog(diagnostics, DiagnosticSeverity::Error, "GLSL linking failed", glslang_program_get_info_log(program.get()));
                AddLog(diagnostics, DiagnosticSeverity::Error, "GLSL linking details", glslang_program_get_info_debug_log(program.get()));
                return false;
            }
            AddLog(diagnostics, DiagnosticSeverity::Warning, "GLSL linking warnings", glslang_program_get_info_log(program.get()));

            if (debugInfo)
            {
                glslang_spv_options_t options{};
                options.generate_debug_info = true;
                options.disable_optimizer = true;
                glslang_program_SPIRV_generate_with_options(program.get(), glslangStage, &options);
            }
            else
            {
                glslang_program_SPIRV_generate(program.get(), glslangStage);
            }

            spirv.resize(glslang_program_SPIRV_get_size(program.get()));
            glslang_program_SPIRV_get(program.get(), spirv.data());
            AddLog(
                diagnostics,
                DiagnosticSeverity::Warning,
                "SPIR-V generation",
                glslang_program_SPIRV_get_messages(program.get()));
            return !spirv.empty();
        }

        void PrintDiagnostics(const ShaderCompileResult& result)
        {
            for (const ShaderDiagnostic& diagnostic : result.diagnostics)
            {
                std::fprintf(stderr, "%s\n", diagnostic.message.c_str());
            }
        }
    }

    ShaderCompilerIdentity GlslangCompiler::GetIdentity() const
    {
        glslang_version_t version{};
        glslang_get_version(&version);
        return {
            .name = "glslang",
            .version = std::format(
                "{}.{}.{}{}",
                version.major,
                version.minor,
                version.patch,
                version.flavor ? version.flavor : "")
        };
    }

    bool GlslangCompiler::Supports(const ShaderCompileRequest& request) const
    {
        return request.language == ShaderLanguage::Glsl && request.outputFormat == ShaderBinaryFormat::Spirv;
    }

    PreparedShaderSource GlslangCompiler::PrepareSource(const ShaderCompileRequest& request) const
    {
        ShaderUtils::ShaderSourceResult sourceResult = ShaderUtils::loadShaderSource({
            .sourcePath = request.sourcePath,
            .source = request.source,
            .includeDirectories = request.includeDirectories,
            .virtualIncludes = request.virtualIncludes
        });
        if (sourceResult.succeeded())
        {
            ShaderUtils::applyShaderDefines(sourceResult.source, request.defines);
        }
        return {
            .source = std::move(sourceResult.source),
            .dependencies = std::move(sourceResult.dependencies),
            .diagnostics = std::move(sourceResult.diagnostics)
        };
    }

    ShaderCompileResult GlslangCompiler::CompilePrepared(
        const ShaderCompileRequest& request,
        const PreparedShaderSource& source) const
    {
        ShaderCompileResult result;
        if (!Supports(request))
        {
            result.diagnostics.push_back({
                DiagnosticSeverity::Error,
                "glslang supports only GLSL to SPIR-V compilation"
            });
            return result;
        }
        if (request.entryPoint != "main")
        {
            result.diagnostics.push_back({
                DiagnosticSeverity::Error,
                "The current glslang C API integration supports only the 'main' entry point"
            });
            return result;
        }
        if (!source.Succeeded())
        {
            result.diagnostics.push_back({DiagnosticSeverity::Error, "Prepared shader source is invalid"});
            return result;
        }

        const ShaderStage stage = request.stage == ShaderStage::Unknown
            ? InferShaderStage(request.sourcePath)
            : request.stage;
        SpirvBinary binary;
        if (CompileSource(stage, source.source, request.debugInfo, binary.words, result.diagnostics))
        {
            result.binary = std::move(binary);
        }
        return result;
    }
}

namespace ShaderCompiler::Vulkan
{
    void initializeGlslang()
    {
        EnsureGlslangInitialized();
    }

    VkShaderStageFlagBits glslangShaderStageToVulkan(glslang_stage_t sh)
    {
        switch (sh)
        {
        case GLSLANG_STAGE_VERTEX:
            return VK_SHADER_STAGE_VERTEX_BIT;
        case GLSLANG_STAGE_FRAGMENT:
            return VK_SHADER_STAGE_FRAGMENT_BIT;
        case GLSLANG_STAGE_GEOMETRY:
            return VK_SHADER_STAGE_GEOMETRY_BIT;
        case GLSLANG_STAGE_TESSCONTROL:
            return VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT;
        case GLSLANG_STAGE_TESSEVALUATION:
            return VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
        case GLSLANG_STAGE_COMPUTE:
            return VK_SHADER_STAGE_COMPUTE_BIT;
        default:
            return VK_SHADER_STAGE_VERTEX_BIT;
        }
    }

    glslang_stage_t glslangShaderStageFromFileName(const char* fileName)
    {
        if (ShaderUtils::endsWith(fileName, ".vert"))
            return GLSLANG_STAGE_VERTEX;

        if (ShaderUtils::endsWith(fileName, ".frag"))
            return GLSLANG_STAGE_FRAGMENT;

        if (ShaderUtils::endsWith(fileName, ".geom"))
            return GLSLANG_STAGE_GEOMETRY;

        if (ShaderUtils::endsWith(fileName, ".comp"))
            return GLSLANG_STAGE_COMPUTE;

        if (ShaderUtils::endsWith(fileName, ".tesc"))
            return GLSLANG_STAGE_TESSCONTROL;

        if (ShaderUtils::endsWith(fileName, ".tese"))
            return GLSLANG_STAGE_TESSEVALUATION;

        return GLSLANG_STAGE_VERTEX;
    }

    size_t compileShaderFile(const ShaderCompilerDesc &desc, std::vector<unsigned int> &SPIRV, const bool debug)
    {
        // entryFile is a string_view: its data() need not be null-terminated.
        std::string entryFile{desc.entryFile};
        const ShaderStage stage = ToShaderStage(glslangShaderStageFromFileName(entryFile.c_str()));
        GlslangCompiler compiler;
        ShaderCompileResult result = compiler.Compile({
            .sourcePath = std::move(entryFile),
            .stage = stage,
            .includeDirectories = desc.includeDirs,
            .defines = desc.defines,
            .debugInfo = debug
        });
        PrintDiagnostics(result);
        const SpirvBinary* binary = result.GetSpirv();
        if (!binary)
        {
            return 0;
        }
        SPIRV.assign(binary->words.begin(), binary->words.end());
        return SPIRV.size();
    }

    size_t compileShaderSource(
        const glslang_stage_t stage,
        const char *source,
        std::vector<unsigned int> &SPIRV,
        const bool debug)
    {
        GlslangCompiler compiler;
        ShaderCompileResult result = compiler.Compile({
            .sourcePath = "generated.glsl",
            .source = source ? source : "",
            .stage = ToShaderStage(stage),
            .debugInfo = debug
        });
        PrintDiagnostics(result);
        const SpirvBinary* binary = result.GetSpirv();
        if (!binary)
        {
            return 0;
        }
        SPIRV.assign(binary->words.begin(), binary->words.end());
        return SPIRV.size();
    }
}
