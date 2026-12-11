#include <mlir/IR/BuiltinOps.h>
#include <mlir/IR/DialectRegistry.h>
#include <mlir/IR/MLIRContext.h>
#include <mlir/Parser/Parser.h>
#include <mlir/InitAllDialects.h>
#include <mlir/Support/LogicalResult.h>
#include <mlir/Tools/mlir-opt/MlirOptMain.h>
#include <llvm/Support/SourceMgr.h>

#include <iostream>

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: rules_mlir_validate MODULE.mlir\n";
    return 2;
  }
  mlir::DialectRegistry registry;
  mlir::registerAllDialects(registry);
  mlir::MLIRContext context(registry);
  llvm::SourceMgr source_manager;
  auto module = mlir::parseSourceFile<mlir::ModuleOp>(argv[1], source_manager, &context);
  if (!module || failed(module->verify())) return 1;
  std::cout << "valid MLIR module: " << argv[1] << '\n';
  return 0;
}
