#pragma once

#include "llvm/IR/IRBuilder.h"

namespace llvm {
class DataLayout;
class LLVMContext;
class Module;
}  // namespace llvm

namespace bezel::codegen {

// The classes of code generation, lowest layer first. A class uses classes of
// lower layers, and those before it on its own line. What it needs from above
// arrives as a value or a callback, never as an `Emitter&`.
//
//   1    IrContext, RuntimeFunctions, RuntimeTypes
//   2    expr_queries, symbol_queries, type_identity, TypeInstantiator,
//        TypeSubstitution, WitnessResolver
//   3    ManagedValue, reportManagedValueDefect
//   4    RefCounting, FrameReferences
//   5    EnumeratorDispatch, InterfaceVariance
//   top  Emitter: everything that has no class of its own yet
//
// A new member that one class or one file uses goes to that class or file, not
// into `Emitter`.

// The LLVM objects of the module being generated, for a class that emits IR.
// They are borrowed: their owner outlives every class that holds an IrContext.
// Nothing else belongs here. A class that needs more takes it as a constructor
// parameter of its own.
struct IrContext {
    llvm::LLVMContext& context;
    llvm::Module& module;
    llvm::IRBuilder<>& builder;
    const llvm::DataLayout& dataLayout;
};

}  // namespace bezel::codegen
