#include <mlir/Conversion/Passes.h>
#include <mlir/ExecutionEngine/ExecutionEngine.h>
#include <mlir/IR/BuiltinOps.h>
#include <mlir/IR/DialectRegistry.h>
#include <mlir/IR/MLIRContext.h>
#include <mlir/InitAllDialects.h>
#include <mlir/Parser/Parser.h>
#include <mlir/Pass/PassManager.h>
#include <mlir/Transforms/Passes.h>
#include <mlir/Target/LLVMIR/Dialect/All.h>
#include <mlir/Target/LLVMIR/Export.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/TargetSelect.h>

#include <cstdlib>
#include <iostream>

int main(int argc, char** argv) {
  if (argc != 7) {
    std::cerr << "usage: rules_jit MODULE.mlir amount risk_score country merchant_category customer_id\n";
    return 2;
  }
  if (llvm::InitializeNativeTarget() || llvm::InitializeNativeTargetAsmPrinter() ||
      llvm::InitializeNativeTargetAsmParser()) {
    std::cerr << "native LLVM target initialization failed\n";
    return 1;
  }
  mlir::DialectRegistry registry;
  mlir::registerAllDialects(registry);
  mlir::registerBuiltinDialectTranslation(registry);
  mlir::registerLLVMDialectTranslation(registry);
  mlir::MLIRContext context(registry);
  llvm::SourceMgr source_manager;
  auto module = mlir::parseSourceFile<mlir::ModuleOp>(argv[1], source_manager, &context);
  if (!module || failed(module->verify())) return 1;

  mlir::PassManager passes(&context);
  passes.addPass(mlir::createArithToLLVMConversionPass());
  passes.addPass(mlir::createConvertControlFlowToLLVMPass());
  passes.addPass(mlir::createConvertFuncToLLVMPass());
  passes.addPass(mlir::createReconcileUnrealizedCastsPass());
  if (failed(passes.run(*module))) return 1;

  auto engine = mlir::ExecutionEngine::create(module.get());
  if (!engine) {
    llvm::logAllUnhandledErrors(engine.takeError(), llvm::errs(), "JIT creation failed: ");
    return 1;
  }
  double amount = std::strtod(argv[2], nullptr);
  double risk_score = std::strtod(argv[3], nullptr);
  std::int64_t country = std::strtoll(argv[4], nullptr, 10);
  std::int64_t merchant_category = std::strtoll(argv[5], nullptr, 10);
  std::int64_t customer_id = std::strtoll(argv[6], nullptr, 10);
  std::int32_t decision = -1;
  if (auto error = (*engine)->invoke("decide", amount, risk_score, country, merchant_category,
                                     customer_id, mlir::ExecutionEngine::result(decision))) {
    llvm::logAllUnhandledErrors(std::move(error), llvm::errs(), "JIT invocation failed: ");
    return 1;
  }
  std::cout << decision << '\n';
  return 0;
}
