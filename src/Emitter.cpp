#include "basicc/pipeline/Stages.hpp"
#include "basicc/llvm/LLVMIR.hpp"

#include <filesystem>
#include <fstream>
#include <limits>
#include <system_error>

#include <llvm/Support/raw_ostream.h>

namespace basicc::emitter {
namespace {

pipeline::StageResult failure(const std::string& message) {
    pipeline::StageResult result;
    result.stage = "artifact emission";
    result.state = pipeline::StageState::Failed;
    result.diagnostics.push_back(message);
    return result;
}

pipeline::StageResult writeArtifact(const std::string& outputPath,
                                    const char* bytes,
                                    std::size_t size) {
    if (outputPath.empty()) return failure("artifact output path is empty");
    if (!bytes && size) return failure("artifact data pointer is null");
    if (size > static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max()))
        return failure("artifact is too large for the host file stream");

    const std::filesystem::path destination(outputPath);
    std::error_code error;
    const auto parent = destination.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, error);
        if (error) return failure("cannot create artifact directory: " + error.message());
    }

    const std::filesystem::path temporary(outputPath + ".tmp");
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        if (!stream) return failure("cannot open temporary artifact '" + temporary.string() + "'");
        if (size) stream.write(bytes, static_cast<std::streamsize>(size));
        stream.flush();
        if (!stream) {
            stream.close();
            std::filesystem::remove(temporary, error);
            return failure("failed while writing artifact '" + outputPath + "'");
        }
    }

    std::filesystem::rename(temporary, destination, error);
    if (error) {
        // Windows does not replace an existing destination during rename.
        std::error_code removeError;
        std::filesystem::remove(destination, removeError);
        error.clear();
        std::filesystem::rename(temporary, destination, error);
    }
    if (error) {
        std::error_code removeError;
        std::filesystem::remove(temporary, removeError);
        return failure("cannot finalize artifact '" + outputPath + "': " + error.message());
    }

    pipeline::StageResult result;
    result.stage = "artifact emission";
    result.state = pipeline::StageState::Implemented;
    return result;
}

} // namespace

pipeline::StageResult Emitter::run() {
    return pipeline::scaffolded("artifact emission requires an output path and generated artifact");
}

pipeline::StageResult Emitter::run(const llvm_backend::LLVMObjectResult& object,
                                   const std::string& outputPath) {
    if (!object.ok()) return failure("cannot emit an invalid or empty LLVM object artifact");
    return writeArtifact(outputPath,
                         reinterpret_cast<const char*>(object.bytes.data()),
                         object.bytes.size());
}

pipeline::StageResult Emitter::run(const llvm_backend::LLVMModuleResult& module,
                                   const std::string& outputPath) {
    if (!module.context || !module.module)
        return failure("cannot emit LLVM IR without a valid LLVM module");

    std::string text;
    llvm::raw_string_ostream stream(text);
    module.module->print(stream, nullptr);
    stream.flush();
    return writeArtifact(outputPath, text.data(), text.size());
}

} // namespace basicc::emitter
