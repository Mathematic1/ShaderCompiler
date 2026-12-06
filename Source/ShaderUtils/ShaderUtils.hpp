#pragma once

#include <ShaderCompiler/ShaderCompiler.hpp>

#include <span>
#include <string>
#include <vector>

namespace ShaderCompiler::ShaderUtils
{
    struct ShaderSourceRequest
    {
        std::string_view sourcePath;
        std::string_view source;
        std::span<const std::string> includeDirectories;
        std::span<const VirtualShaderInclude> virtualIncludes;
    };

    struct ShaderSourceResult
    {
        std::string source;
        std::vector<std::string> dependencies;
        std::vector<ShaderDiagnostic> diagnostics;

        [[nodiscard]] bool succeeded() const;
    };

	bool endsWith(const char* s, const char* part);

    [[nodiscard]] ShaderSourceResult loadShaderSource(const ShaderSourceRequest& request);

	std::string readShaderFile(std::string_view fileName, std::span<const std::string> includeDirs = {})
            noexcept(false);

	void applyShaderDefines(std::string& shaderSource, std::span<const std::string> defines);

	void printShaderSource(const char* text);
}
