#include "basicc/pipeline/Stages.hpp"
#include "basicc/llvm/LLVMIR.hpp"

#include <llvm/IR/Verifier.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/CodeGen.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/StringMap.h>
#include <utility>
#if __has_include(<llvm/TargetParser/Triple.h>)
#include <llvm/TargetParser/Triple.h>
#else
#include <llvm/ADT/Triple.h>
#endif
#if __has_include(<llvm/TargetParser/Host.h>)
#include <llvm/TargetParser/Host.h>
#else
#include <llvm/Support/Host.h>
#endif
#include <llvm/Config/llvm-config.h>
#include <optional>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/raw_ostream.h>

namespace basicc::llvm_backend {

namespace {
std::pair<std::string, std::string> detectedHostTarget() {
    llvm::StringMap<bool> hostFeatures;
    if (!llvm::sys::getHostCPUFeatures(hostFeatures)) {
        // A generic target is safer than assuming features from a CPU name
        // when the runtime feature probe is unavailable.
        return {"generic", ""};
    }

    std::string featureString;
    for (const auto& feature : hostFeatures) {
        if (!featureString.empty()) featureString += ",";
        featureString += feature.getValue() ? "+" : "-";
        featureString += feature.getKey().str();
    }
    return {llvm::sys::getHostCPUName().str(), std::move(featureString)};
}
} // namespace

pipeline::StageResult Optimizer::run() {
    return pipeline::scaffolded("LLVM optimization requires a generated LLVM module");
}

pipeline::StageResult Optimizer::run(LLVMModuleResult& result, unsigned optimizationLevel) {
    pipeline::StageResult stage;
    stage.stage = "LLVM optimization";
    if (!result.context || !result.module) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM module or context is missing");
        return stage;
    }
    if (optimizationLevel > 3) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM optimization level must be between 0 and 3");
        return stage;
    }

    if (llvm::InitializeNativeTarget() ||
        llvm::InitializeNativeTargetAsmPrinter() ||
        llvm::InitializeNativeTargetAsmParser()) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM target initialization failed before optimization");
        return stage;
    }
#if LLVM_VERSION_MAJOR >= 21
    const std::string moduleTargetTriple = result.module->getTargetTriple().str();
#else
    const std::string moduleTargetTriple = result.module->getTargetTriple();
#endif
    const std::string targetTriple = moduleTargetTriple.empty()
        ? llvm::sys::getDefaultTargetTriple() : moduleTargetTriple;
    std::string targetError;
    const llvm::Target* selectedTarget =
        llvm::TargetRegistry::lookupTarget(targetTriple, targetError);
    if (!selectedTarget) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back(
            "Unable to configure optimization target '" + targetTriple + "': " + targetError
        );
        return stage;
    }
    llvm::TargetOptions targetOptions;
    const auto hostTarget = targetTriple == llvm::sys::getDefaultTargetTriple()
        ? detectedHostTarget()
        : std::pair<std::string, std::string>{"generic", ""};
#if LLVM_VERSION_MAJOR >= 21
    std::unique_ptr<llvm::TargetMachine> optimizationTarget(
        selectedTarget->createTargetMachine(
            llvm::Triple(targetTriple),
            hostTarget.first,
            hostTarget.second, targetOptions,
            std::nullopt, std::nullopt, llvm::CodeGenOptLevel::Default, false
        )
    );
#elif LLVM_VERSION_MAJOR >= 18
    std::unique_ptr<llvm::TargetMachine> optimizationTarget(
        selectedTarget->createTargetMachine(
            targetTriple,
            targetTriple == llvm::sys::getDefaultTargetTriple()
                ? llvm::sys::getHostCPUName().str() : "generic",
            "", targetOptions,
            std::nullopt, std::nullopt, llvm::CodeGenOptLevel::Default, false
        )
    );
#else
    std::unique_ptr<llvm::TargetMachine> optimizationTarget(
        selectedTarget->createTargetMachine(
            targetTriple,
            targetTriple == llvm::sys::getDefaultTargetTriple()
                ? llvm::sys::getHostCPUName().str() : "generic",
            "", targetOptions, llvm::None,
            llvm::CodeModel::Default, llvm::CodeGenOpt::Default
        )
    );
#endif
    if (!optimizationTarget) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back(
            "LLVM could not create an optimization target for '" + targetTriple + "'"
        );
        return stage;
    }
#if LLVM_VERSION_MAJOR >= 21
    result.module->setTargetTriple(llvm::Triple(targetTriple));
#else
    result.module->setTargetTriple(targetTriple);
#endif
    result.module->setDataLayout(optimizationTarget->createDataLayout());

    std::string verificationMessage;
    llvm::raw_string_ostream verificationStream(verificationMessage);
    if (llvm::verifyModule(*result.module, &verificationStream)) {
        verificationStream.flush();
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM input verification failed: " + verificationMessage);
        return stage;
    }

    llvm::PassBuilder passBuilder;
    llvm::LoopAnalysisManager loopAnalysisManager;
    llvm::FunctionAnalysisManager functionAnalysisManager;
    llvm::CGSCCAnalysisManager cgsccAnalysisManager;
    llvm::ModuleAnalysisManager moduleAnalysisManager;

    passBuilder.registerModuleAnalyses(moduleAnalysisManager);
    passBuilder.registerCGSCCAnalyses(cgsccAnalysisManager);
    passBuilder.registerFunctionAnalyses(functionAnalysisManager);
    passBuilder.registerLoopAnalyses(loopAnalysisManager);
    passBuilder.crossRegisterProxies(
        loopAnalysisManager,
        functionAnalysisManager,
        cgsccAnalysisManager,
        moduleAnalysisManager
    );

    llvm::OptimizationLevel level = llvm::OptimizationLevel::O2;
    switch (optimizationLevel) {
    case 0: level = llvm::OptimizationLevel::O0; break;
    case 1: level = llvm::OptimizationLevel::O1; break;
    case 2: level = llvm::OptimizationLevel::O2; break;
    case 3: level = llvm::OptimizationLevel::O3; break;
    }

    auto modulePipeline = passBuilder.buildPerModuleDefaultPipeline(level);
    modulePipeline.run(*result.module, moduleAnalysisManager);

    verificationMessage.clear();
    llvm::raw_string_ostream outputStream(verificationMessage);
    if (llvm::verifyModule(*result.module, &outputStream)) {
        outputStream.flush();
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM optimization produced invalid IR: " + verificationMessage);
        return stage;
    }

    stage.state = pipeline::StageState::Implemented;
    return stage;
}

pipeline::StageResult TargetCodeGenerator::run() {
    return pipeline::scaffolded("LLVM target code generation requires a generated module and output artifact");
}

pipeline::StageResult TargetCodeGenerator::run(
    LLVMModuleResult& result,
    LLVMObjectResult& output,
    const std::string& requestedTriple,
    const std::string& cpu
) {
    output = LLVMObjectResult{};
    pipeline::StageResult stage;
    stage.stage = "LLVM target code generation";

    if (!result.context || !result.module) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM module or context is missing");
        return stage;
    }

    if (llvm::InitializeNativeTarget()) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM native target initialization failed");
        return stage;
    }
    if (llvm::InitializeNativeTargetAsmPrinter()) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM native assembly printer initialization failed");
        return stage;
    }
    if (llvm::InitializeNativeTargetAsmParser()) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM native assembly parser initialization failed");
        return stage;
    }

    const std::string triple = requestedTriple.empty()
        ? llvm::sys::getDefaultTargetTriple()
        : requestedTriple;
    std::string lookupError;
    const llvm::Target* target = llvm::TargetRegistry::lookupTarget(triple, lookupError);
    if (!target) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("Unable to select target '" + triple + "': " + lookupError);
        return stage;
    }

    llvm::TargetOptions options;
    const llvm::Triple targetTriple(triple);
    const auto hostTarget = cpu.empty() && triple == llvm::sys::getDefaultTargetTriple()
        ? detectedHostTarget()
        : std::pair<std::string, std::string>{"generic", ""};
// ELF objects must be position-independent because modern Linux toolchains
    // link PIE executables by default. Static relocations otherwise fail at the
    // final link step even though LLVM object emission itself succeeds.
#if LLVM_VERSION_MAJOR >= 21
    const std::optional<llvm::Reloc::Model> relocationModel =
        targetTriple.isOSBinFormatELF()
            ? std::optional<llvm::Reloc::Model>(llvm::Reloc::PIC_)
            : std::nullopt;
    std::unique_ptr<llvm::TargetMachine> targetMachine(
        target->createTargetMachine(
            targetTriple,
            cpu.empty() ? hostTarget.first : cpu,
            cpu.empty() ? hostTarget.second : "",
            options, relocationModel, std::nullopt,
            llvm::CodeGenOptLevel::Default, false
        )
    );
#elif LLVM_VERSION_MAJOR >= 18
    const std::optional<llvm::Reloc::Model> relocationModel =
        targetTriple.isOSBinFormatELF()
            ? std::optional<llvm::Reloc::Model>(llvm::Reloc::PIC_)
            : std::nullopt;
    std::unique_ptr<llvm::TargetMachine> targetMachine(
        target->createTargetMachine(
            triple,
            cpu.empty() ? hostTarget.first : cpu,
            cpu.empty() ? hostTarget.second : "",
            options, relocationModel, std::nullopt,
            llvm::CodeGenOptLevel::Default, false
        )
    );
#else
    const llvm::Optional<llvm::Reloc::Model> relocationModel =
        targetTriple.isOSBinFormatELF()
            ? llvm::Optional<llvm::Reloc::Model>(llvm::Reloc::PIC_)
            : llvm::None;
    std::unique_ptr<llvm::TargetMachine> targetMachine(
        target->createTargetMachine(
            triple,
            cpu.empty() ? hostTarget.first : cpu,
            cpu.empty() ? hostTarget.second : "",
            options, relocationModel,
            llvm::CodeModel::Default, llvm::CodeGenOpt::Default
        )
    );
#endif
    if (!targetMachine) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM could not create a target machine for '" + triple + "'");
        return stage;
    }

#if LLVM_VERSION_MAJOR >= 21
    result.module->setTargetTriple(targetTriple);
#else
    result.module->setTargetTriple(triple);
#endif
    result.module->setDataLayout(targetMachine->createDataLayout());

    std::string verificationMessage;
    llvm::raw_string_ostream verificationStream(verificationMessage);
    if (llvm::verifyModule(*result.module, &verificationStream)) {
        verificationStream.flush();
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM target input verification failed: " + verificationMessage);
        return stage;
    }

    llvm::SmallVector<char, 0> objectBuffer;
    llvm::raw_svector_ostream objectStream(objectBuffer);
    llvm::legacy::PassManager passManager;
#if LLVM_VERSION_MAJOR >= 18
    constexpr auto fileType = llvm::CodeGenFileType::ObjectFile;
#else
    constexpr auto fileType = llvm::CGFT_ObjectFile;
#endif
    if (targetMachine->addPassesToEmitFile(passManager, objectStream, nullptr, fileType)) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM target does not support object-file emission");
        return stage;
    }

    passManager.run(*result.module);
    if (objectBuffer.empty()) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM target code generation produced an empty object file");
        return stage;
    }

    output.bytes.assign(objectBuffer.begin(), objectBuffer.end());
    output.targetTriple = triple;
    stage.state = pipeline::StageState::Implemented;
    return stage;
}

} // namespace basicc::llvm_backend
