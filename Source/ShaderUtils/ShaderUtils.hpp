#pragma once

#include <string>
#include <span>

namespace ShaderCompiler::ShaderUtils
{
	bool endsWith(const char* s, const char* part);

	std::string readShaderFile(std::string_view fileName, std::span<const std::string> includeDirs = {})
            noexcept(false);

	void applyShaderDefines(std::string& shaderSource, std::span<const std::string> defines);

	void printShaderSource(const char* text);
}
