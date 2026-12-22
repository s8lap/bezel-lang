#pragma once

#include <vector>

namespace llvm {
class Function;
class Module;
class Type;
}  // namespace llvm

namespace bezel::codegen {

// The external C functions that generated code calls: the Bezel runtime
// (`bz_*`) and libc. The module holds the declarations, so this class keeps
// none. It knows nothing of what a function does.
class RuntimeFunctions {
public:
    explicit RuntimeFunctions(llvm::Module& module) : module_(module) {}

    // The function `name` of the module, declared on first use. A later call
    // returns that first declaration and does not look at `ret` and `args`.
    llvm::Function* declare(const char* name, llvm::Type* ret,
                            std::vector<llvm::Type*> args);

private:
    llvm::Module& module_;
};

}  // namespace bezel::codegen
