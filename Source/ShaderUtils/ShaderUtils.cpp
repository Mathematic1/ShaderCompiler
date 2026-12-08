#include <ShaderUtils/ShaderUtils.hpp>

#include <fstream>
#include <filesystem>
#include <ranges>
#include <array>
#include <vector>
#include <format>
#include <optional>
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <utility>

namespace ShaderCompiler::ShaderUtils
{
        namespace {

            /**
             * @brief Token for find header declaration.
             */
            constexpr std::string_view headerToken{"#include"};

            /**
             * @brief UTF8 file's mark.
             */
            constexpr std::array<unsigned char, 3> BOM{0xEF, 0xBB, 0xBF};

            constexpr auto isWhitespace = [](char c) { return c == ' ' || c == '\t'; };
            constexpr auto isNewline    = [](char c) { return c == '\n' || c == '\r'; };

            struct IncludeDirective {
                std::filesystem::path name;
                std::string::iterator tokenBegin;
                std::string::iterator eraseEnd;
            };

            /**
             * @brief Reads file and returns this one's content via str.
             *
             * @param file_name File path.
             * @return File content.
             */
            [[nodiscard]]
            std::string readFile(const std::filesystem::path& path) {
                std::ifstream file{path, std::ios::in | std::ios::binary};
                // Checked before exceptions() is armed: arming it on a failed stream throws at once with a
                // message that does not name the file.
                if (!file) {
                    throw std::runtime_error(std::format("Can't open file: {}", path.string()));
                }
                file.exceptions(std::ios::failbit | std::ios::badbit);

                return {std::istreambuf_iterator<char>(file),
                        std::istreambuf_iterator<char>()};
            }

            void stripBom(std::string& sourceCode) {
                if (sourceCode.size() >= BOM.size() &&
                    std::ranges::equal(
                        sourceCode.begin(), sourceCode.begin() + std::ssize(BOM),
                        BOM.begin(), BOM.end(),
                        [](const char value, const unsigned char mark) {
                            return static_cast<unsigned char>(value) == mark;
                        }))
                {
                    std::fill_n(sourceCode.begin(), BOM.size(), ' ');
                }
            }

            [[nodiscard]]
            std::filesystem::path normalizePath(const std::filesystem::path& path) {
                std::error_code error;
                auto normalized = std::filesystem::weakly_canonical(path, error);
                if (!error) {
                    return normalized;
                }

                error.clear();
                normalized = std::filesystem::absolute(path, error);
                return (error ? path : normalized).lexically_normal();
            }

            [[nodiscard]]
            std::filesystem::path findHeaderFile(
                const std::filesystem::path& includeName,
                std::span<const std::string> includeDirs,
                const std::filesystem::path& currentFileDir)
            {
                if (auto it = std::ranges::find_if(includeDirs, [&](const auto& dir) {
                        return std::filesystem::exists(std::filesystem::path(dir) / includeName);
                    }); it != includeDirs.end())
                {
                    return std::filesystem::path(*it) / includeName;
                }

                for (auto dir = currentFileDir; !dir.empty(); ) {
                    if (auto candidate = dir / includeName; std::filesystem::exists(candidate)) {
                        return candidate;
                    }
                    auto parent = dir.parent_path();
                    if (parent == dir) break;
                    dir = std::move(parent);
                }

                throw std::runtime_error(std::format("Error on searching header file: {}", includeName.string()));
            }

            [[nodiscard]]
            std::optional<IncludeDirective> tryParseIncludeOnLine(
                std::string& out,
                std::string::iterator searchFrom)
            {
                const auto tokenMatch = std::ranges::search(
                    searchFrom, out.end(),
                    headerToken.begin(), headerToken.end()
                );

                if (tokenMatch.begin() == out.end()) {
                    return std::nullopt;
                }

                const auto lineEnd = std::find(tokenMatch.begin(), out.end(), '\n');
                const auto nextLine = (lineEnd == out.end()) ? out.end() : std::next(lineEnd);

                auto makeSkip = [&]() {
                    return IncludeDirective{.name = {}, .tokenBegin = nextLine, .eraseEnd = nextLine};
                };

                // Ensure only whitespace between line start and #include
                const auto lineStart = std::find_if(
                    std::make_reverse_iterator(tokenMatch.begin()),
                    std::make_reverse_iterator(out.begin()),
                    isNewline
                ).base();

                if (!std::ranges::all_of(lineStart, tokenMatch.begin(), isWhitespace)) {
                    return makeSkip();
                }

                // Skip whitespace after "#include"
                auto p = std::find_if_not(tokenMatch.begin() + std::ssize(headerToken), lineEnd, isWhitespace);

                if (p == lineEnd || (*p != '<' && *p != '"')) {
                    return makeSkip();
                }

                const char close = (*p == '<') ? '>' : '"';
                const auto fileBegin = std::next(p);
                const auto fileEnd = std::find(fileBegin, lineEnd, close);
                // An empty name would read as a line without an include: replaceHeaders then finds this very
                // token again and never gets past it.
                if (fileEnd == lineEnd || fileEnd == fileBegin) {
                    throw std::runtime_error("Error on parsing include token in line");
                }

                return IncludeDirective{
                    .name = std::filesystem::path(fileBegin, fileEnd),
                    .tokenBegin = tokenMatch.begin(),
                    .eraseEnd = std::next(fileEnd)
                };
            }

            [[nodiscard]]
            const VirtualShaderInclude* findVirtualInclude(
                const std::filesystem::path& includeName,
                std::span<const VirtualShaderInclude> virtualIncludes)
            {
                const std::string normalizedName = includeName.lexically_normal().generic_string();
                const auto found = std::ranges::find_if(virtualIncludes, [&](const VirtualShaderInclude& include) {
                    return std::filesystem::path(include.name).lexically_normal().generic_string() == normalizedName;
                });
                return found == virtualIncludes.end() ? nullptr : &*found;
            }

            void addDependency(
                const std::filesystem::path& path,
                std::vector<std::string>& dependencies)
            {
                const std::string dependency = normalizePath(path).generic_string();
                if (std::ranges::find(dependencies, dependency) == dependencies.end()) {
                    dependencies.push_back(dependency);
                }
            }

            [[nodiscard]]
            std::string replaceHeaders(
                std::string_view srcCode,
                std::span<const std::string> includeDirs,
                std::span<const VirtualShaderInclude> virtualIncludes,
                std::vector<std::string>& includeStack,
                std::vector<std::string>& dependencies,
                const std::filesystem::path& currentFileDir)
            {
                std::string out{srcCode};
                auto currentIt = out.begin();

                while (currentIt != out.end()) {
                    auto parsed = tryParseIncludeOnLine(out, currentIt);
                    if (!parsed) break;

                    if (parsed->name.empty()) {
                        currentIt = parsed->tokenBegin;
                        continue;
                    }

                    std::string includeKey;
                    std::string includeSource;
                    std::filesystem::path includeDirectory = currentFileDir;
                    if (const VirtualShaderInclude* virtualInclude = findVirtualInclude(parsed->name, virtualIncludes)) {
                        includeKey = "virtual://" + parsed->name.lexically_normal().generic_string();
                        includeSource = virtualInclude->source;
                        stripBom(includeSource);
                    } else {
                        const auto fullPath = normalizePath(findHeaderFile(parsed->name, includeDirs, currentFileDir));
                        includeKey = fullPath.generic_string();
                        includeSource = readFile(fullPath);
                        stripBom(includeSource);
                        includeDirectory = fullPath.parent_path();
                        addDependency(fullPath, dependencies);
                    }

                    if (std::ranges::find(includeStack, includeKey) != includeStack.end()) {
                        throw std::runtime_error(std::format("Cyclic include detected: {}", includeKey));
                    }

                    includeStack.push_back(includeKey);
                    const auto expanded = replaceHeaders(
                        includeSource, includeDirs, virtualIncludes, includeStack, dependencies, includeDirectory
                    );
                    includeStack.pop_back();

                    currentIt = out.erase(parsed->tokenBegin, parsed->eraseEnd);
                    auto insertPos = out.insert(currentIt, expanded.begin(), expanded.end());
                    currentIt = insertPos + static_cast<std::ptrdiff_t>(expanded.size());
                }

                return out;
            }
        }

    bool ShaderSourceResult::succeeded() const
    {
        return std::ranges::none_of(diagnostics, [](const ShaderDiagnostic& diagnostic) {
            return diagnostic.severity == DiagnosticSeverity::Error;
        });
    }

	bool endsWith(const char* s, const char* part)
	{
        return std::string_view{s}.ends_with(part);
	}

    ShaderSourceResult loadShaderSource(const ShaderSourceRequest& request)
    {
        ShaderSourceResult result;
        try {
            std::filesystem::path sourcePath{request.sourcePath};
            std::string sourceCode;
            std::string rootKey;
            if (!request.source.empty()) {
                sourceCode = request.source;
                rootKey = request.sourcePath.empty()
                    ? "memory://shader"
                    : "memory://" + sourcePath.lexically_normal().generic_string();
            } else {
                if (request.sourcePath.empty()) {
                    throw std::runtime_error("Shader request has neither source nor source path");
                }
                sourcePath = normalizePath(sourcePath);
                sourceCode = readFile(sourcePath);
                rootKey = sourcePath.generic_string();
                addDependency(sourcePath, result.dependencies);
            }

            stripBom(sourceCode);
            std::vector<std::string> includeStack{rootKey};
            result.source = replaceHeaders(
                sourceCode,
                request.includeDirectories,
                request.virtualIncludes,
                includeStack,
                result.dependencies,
                sourcePath.parent_path()
            );
            // PreparedShaderSource::Succeeded() rejects an empty source; without this the failure has no reason.
            if (result.source.empty()) {
                throw std::runtime_error(std::format("Shader source is empty: {}", rootKey));
            }
        } catch (const std::exception& e) {
            result.diagnostics.push_back({DiagnosticSeverity::Error, e.what()});
        }
        return result;
    }

	std::string readShaderFile(const std::string_view fileName, const std::span<const std::string> includeDirs)
	{
        const ShaderSourceResult result = loadShaderSource({
            .sourcePath = fileName,
            .includeDirectories = includeDirs
        });
        if (!result.succeeded()) {
            for (const ShaderDiagnostic& diagnostic : result.diagnostics) {
                std::printf("Error on loading shader program: %s\n", diagnostic.message.c_str());
            }
            return {};
        }
        return result.source;
	}

	void applyShaderDefines(std::string& shaderSource, std::span<const std::string> defines)
	{
            if (defines.empty())
            {
                return;
            }

            std::string defineBlock;
            for (const std::string& define : defines)
            {
                if (!define.empty())
                {
                    defineBlock += "#define ";
                    defineBlock += define;
                    defineBlock.push_back('\n');
                }
            }
            if (defineBlock.empty())
            {
                return;
            }

            // #version may follow white space (a stripped BOM included) and comments of both kinds; the defines
            // go right after its line, since nothing but comments may precede #version.
            size_t insertPosition = 0;
            for (size_t position = 0; position < shaderSource.size();)
            {
                position = shaderSource.find_first_not_of(" \t\r\n", position);
                if (position == std::string::npos)
                {
                    break;
                }
                if (shaderSource.compare(position, 2, "//") == 0)
                {
                    position = shaderSource.find('\n', position);
                    continue;
                }
                if (shaderSource.compare(position, 2, "/*") == 0)
                {
                    const size_t commentEnd = shaderSource.find("*/", position + 2);
                    position = commentEnd == std::string::npos ? commentEnd : commentEnd + 2;
                    continue;
                }
                if (shaderSource.compare(position, 8, "#version") == 0)
                {
                    const size_t lineEnd = shaderSource.find('\n', position);
                    if (lineEnd == std::string::npos)
                    {
                        shaderSource.push_back('\n');
                    }
                    insertPosition = lineEnd == std::string::npos ? shaderSource.size() : lineEnd + 1;
                }
                break;
            }
            shaderSource.insert(insertPosition, defineBlock);
	}

	void printShaderSource(const char* text)
	{
		int line = 1;
		printf("\n(%3i) ", line);
		while (text && *text++)
		{
			if (*text == '\n') printf("\n(%3i) ", ++line);
			else if (*text == '\r') {}
			else printf("%c", *text);
		}
		printf("\n");
	}
}
