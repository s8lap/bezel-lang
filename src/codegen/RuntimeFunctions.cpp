#include "codegen/RuntimeFunctions.hpp"

#include "llvm/IR/DerivedTypes.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/Module.h"

namespace bezel::codegen {

llvm::Function* RuntimeFunctions::declare(const char* name, llvm::Type* ret,
                                          std::vector<llvm::Type*> args) {
    if (auto* f = module_.getFunction(name)) return f;
    auto* ft = llvm::FunctionType::get(ret, args, /*variadic=*/false);
    return llvm::Function::Create(ft, llvm::Function::ExternalLinkage, name,
                                  &module_);
}

}  // namespace bezel::codegen
