#pragma once

#include "codegen/TypeSubstitution.hpp"

namespace llvm {
class StructType;
class Value;
}  // namespace llvm

namespace bezel::ast {
struct Expr;
}  // namespace bezel::ast

namespace bezel::sema {
struct FieldSymbol;
}  // namespace bezel::sema

namespace bezel::codegen {

class Emitter;

// The slots of the primary-constructor parameters (§22.10). A parameter is a
// field of the object, and an argument reaches it without an assignment: from
// `new K(e)`, from a `this(...)` or `base(...)` call, from the inheritance
// clause, or from a default. All of them store through `store`.
class PrimaryCtorSlots {
public:
    explicit PrimaryCtorSlots(Emitter& em) : em_(em) {}

    // Stores `v`, the value of `src`, in the slot `fs` of the new object, and
    // returns what it stored. `src` is null for the default of an imported
    // parameter. `srcScope` binds the type parameters that the type of `src`
    // may name; the active substitution binds those of the slot. `outlived`:
    // the object outlives the scope that evaluates `src`.
    llvm::Value* store(llvm::StructType* objectTy, llvm::Value* object,
                       const sema::FieldSymbol* fs, llvm::Value* v,
                       const ast::Expr* src,
                       const TypeSubstitution::Bindings& srcScope,
                       bool outlived);

private:
    Emitter& em_;
};

}  // namespace bezel::codegen
