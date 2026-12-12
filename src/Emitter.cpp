#include "argonc/pipeline/Stages.hpp"
#include "argonc/llvm/LLVMIR.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <system_error>

#include <llvm/Support/raw_ostream.h>

namespace argonc::emitter {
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

    static std::atomic<std::uint64_t> temporarySequence{0};
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::string suffix = ".tmp." + std::to_string(nonce) + "." +
        std::to_string(temporarySequence.fetch_add(1, std::memory_order_relaxed));
    const std::filesystem::path temporary(outputPath + suffix);
    const std::filesystem::path backup(outputPath + suffix + ".backup");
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
        // Preserve the previous artifact while retrying replacement on platforms
        // whose rename operation cannot overwrite an existing destination.
        std::error_code backupError;
        const bool destinationExists = std::filesystem::exists(destination, backupError) &&
                                       !backupError;
        if (destinationExists)
            std::filesystem::rename(destination, backup, backupError);
        if (backupError) {
            std::error_code cleanupError;
            std::filesystem::remove(temporary, cleanupError);
            return failure("cannot preserve existing artifact '" + outputPath +
                           "': " + backupError.message());
        }

        error.clear();
        std::filesystem::rename(temporary, destination, error);
        if (error) {
            if (destinationExists) {
                std::error_code restoreError;
                std::filesystem::rename(backup, destination, restoreError);
            }
            std::error_code cleanupError;
            std::filesystem::remove(temporary, cleanupError);
            return failure("cannot finalize artifact '" + outputPath + "': " + error.message());
        }
        if (destinationExists) {
            std::error_code cleanupError;
            std::filesystem::remove(backup, cleanupError);
        }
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

} // namespace argonc::emitter
