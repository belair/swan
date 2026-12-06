#pragma once

#include "basicc/pipeline/Stage.hpp"

#include <string>
#include <vector>

namespace basicc::linker {

struct RuntimeRequest {
    std::string libraryName{"swan_runtime"};
    std::vector<std::string> searchPaths;
};

struct RuntimeResult {
    std::string libraryPath;
    std::vector<std::string> diagnostics;
    bool ok() const noexcept { return !libraryPath.empty() && diagnostics.empty(); }
};

struct LinkRequest {
    std::string driver{"clang++"};
    std::string outputPath;
    std::vector<std::string> objectFiles;
    std::vector<std::string> libraryDirectories;
    std::vector<std::string> libraries;
    std::vector<std::string> arguments;
    bool sharedLibrary{false};
};

struct LinkResult {
    int exitCode{-1};
    std::vector<std::string> diagnostics;
    bool ok() const noexcept { return exitCode == 0 && diagnostics.empty(); }
};

class RuntimeResolver {
public:
    static pipeline::StageResult run();
    static pipeline::StageResult run(const RuntimeRequest& request, RuntimeResult& result);
};

class Linker {
public:
    static pipeline::StageResult run();
    static pipeline::StageResult run(const LinkRequest& request, LinkResult& result);
};

} // namespace basicc::linker
