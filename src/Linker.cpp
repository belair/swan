#include "argonc/linker/Linker.hpp"

#include <cerrno>
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace argonc::linker {
namespace {

pipeline::StageResult failed(const std::string& stage, const std::string& message) {
    pipeline::StageResult result;
    result.stage = stage;
    result.state = pipeline::StageState::Failed;
    result.diagnostics.push_back(message);
    return result;
}

bool isFile(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error) && !error;
}

std::vector<std::string> runtimeCandidates(const std::string& name) {
    if (name.empty()) return {};
    const std::filesystem::path path(name);
    if (path.has_parent_path() || path.has_extension()) return {name};
#ifdef _WIN32
    return {name + ".lib", "lib" + name + ".lib", name + ".dll"};
#elif defined(__APPLE__)
    return {"lib" + name + ".dylib", "lib" + name + ".a", "lib" + name + ".so"};
#else
    return {"lib" + name + ".so", "lib" + name + ".a", "lib" + name + ".dylib"};
#endif
}

int execute(const std::vector<std::string>& arguments) {
    if (arguments.empty()) return -1;
#ifdef _WIN32
    std::vector<const char*> argv;
    argv.reserve(arguments.size() + 1);
    for (const auto& argument : arguments) argv.push_back(argument.c_str());
    argv.push_back(nullptr);
    return _spawnvp(_P_WAIT, arguments.front().c_str(), argv.data());
#else
    const pid_t child = fork();
    if (child < 0) return -1;
    if (child == 0) {
        std::vector<char*> argv;
        argv.reserve(arguments.size() + 1);
        for (const auto& argument : arguments)
            argv.push_back(const_cast<char*>(argument.c_str()));
        argv.push_back(nullptr);
        execvp(argv.front(), argv.data());
        _exit(errno == ENOENT ? 127 : 126);
    }
    int status = 0;
    while (waitpid(child, &status, 0) < 0) {
        if (errno == EINTR) continue;
        return -1;
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return -1;
#endif
}

} // namespace

pipeline::StageResult RuntimeResolver::run() {
    return pipeline::scaffolded("runtime resolution requires a runtime name and search paths");
}

pipeline::StageResult RuntimeResolver::run(const RuntimeRequest& request, RuntimeResult& result) {
    result = RuntimeResult{};
    if (request.libraryName.empty())
        return failed("runtime resolution", "runtime library name is empty");

    const auto candidates = runtimeCandidates(request.libraryName);
    for (const auto& directory : request.searchPaths) {
        if (directory.empty()) continue;
        for (const auto& candidate : candidates) {
            const auto path = std::filesystem::path(directory) / candidate;
            if (isFile(path)) {
                result.libraryPath = std::filesystem::absolute(path).string();
                pipeline::StageResult stage;
                stage.stage = "runtime resolution";
                stage.state = pipeline::StageState::Implemented;
                return stage;
            }
        }
    }

    for (const auto& candidate : candidates) {
        const std::filesystem::path path(candidate);
        if (isFile(path)) {
            result.libraryPath = std::filesystem::absolute(path).string();
            pipeline::StageResult stage;
            stage.stage = "runtime resolution";
            stage.state = pipeline::StageState::Implemented;
            return stage;
        }
    }

    const std::string message = "runtime library '" + request.libraryName +
        "' was not found in the configured search paths";
    result.diagnostics.push_back(message);
    return failed("runtime resolution", message);
}

pipeline::StageResult Linker::run() {
    return pipeline::scaffolded("linking requires object files and an output path");
}

pipeline::StageResult Linker::run(const LinkRequest& request, LinkResult& result) {
    result = LinkResult{};
    if (request.driver.empty()) {
        result.diagnostics.emplace_back("linker driver is empty");
        return failed("linker", result.diagnostics.back());
    }
    if (request.outputPath.empty()) {
        result.diagnostics.emplace_back("link output path is empty");
        return failed("linker", result.diagnostics.back());
    }
    if (request.objectFiles.empty()) {
        result.diagnostics.emplace_back("no object files were supplied to the linker");
        return failed("linker", result.diagnostics.back());
    }

    const auto output = std::filesystem::absolute(request.outputPath).lexically_normal();
    for (const auto& object : request.objectFiles) {
        if (!isFile(object)) {
            result.diagnostics.push_back("link input is not a regular file: '" + object + "'");
            return failed("linker", result.diagnostics.back());
        }
        if (std::filesystem::absolute(object).lexically_normal() == output) {
            result.diagnostics.emplace_back("link output must not overwrite an input object file");
            return failed("linker", result.diagnostics.back());
        }
    }

    std::error_code error;
    const auto parent = output.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, error);
        if (error) {
            result.diagnostics.push_back("cannot create link output directory: " + error.message());
            return failed("linker", result.diagnostics.back());
        }
    }

    std::vector<std::string> arguments;
    arguments.push_back(request.driver);
    if (request.sharedLibrary) arguments.emplace_back("-shared");
    arguments.emplace_back("-o");
    arguments.push_back(output.string());
    for (const auto& directory : request.libraryDirectories) {
        if (!directory.empty()) {
            arguments.emplace_back("-L" + directory);
        }
    }
    arguments.insert(arguments.end(), request.objectFiles.begin(), request.objectFiles.end());
    for (const auto& library : request.libraries) {
        if (library.empty()) continue;
        arguments.push_back(library.front() == '-' ? library : "-l" + library);
    }
    arguments.insert(arguments.end(), request.arguments.begin(), request.arguments.end());

    result.exitCode = execute(arguments);
    if (result.exitCode != 0) {
        result.diagnostics.push_back(
            result.exitCode < 0
                ? "failed to launch linker driver '" + request.driver + "'"
                : "linker driver exited with status " + std::to_string(result.exitCode)
        );
        return failed("linker", result.diagnostics.back());
    }
    if (!isFile(output)) {
        result.diagnostics.emplace_back("linker reported success but produced no output artifact");
        return failed("linker", result.diagnostics.back());
    }

    pipeline::StageResult stage;
    stage.stage = "linker";
    stage.state = pipeline::StageState::Implemented;
    return stage;
}

} // namespace argonc::linker
