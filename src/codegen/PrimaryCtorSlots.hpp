#pragma once

#include <cstddef>
#include <unordered_map>
#include <vector>

#include "codegen/TypeSubstitution.hpp"

namespace llvm {
class StructType;
class Value;
}  // namespace llvm

namespace bezel::ast {
struct CallArgument;
struct Expr;
struct NewExpr;
struct Node;
}  // namespace bezel::ast

namespace bezel::sema {
struct FieldSymbol;
struct Symbol;
struct TypeSymbol;
}  // namespace bezel::sema

namespace bezel::codegen {

class Emitter;

// The slots of the primary-constructor parameters (§22.10). A parameter is a
// field of the object, and an argument reaches it without an assignment: from
// `new K(e)`, from a `this(...)` or `base(...)` call, from the inheritance
// clause, or from a default. All of them store through `store`.
//
// A slot declared `Object` or an interface holds a box (§8.6) for as long as it
// refers to it (§37.8, *Held while referenced*, v0.377), and the disposer of the
// object releases it. So the slot needs one reference. It takes one of its own
// where the source gives its reference back later: a local with a release at the
// end of its scope, or a field. It takes over the reference of a source that
// nothing else releases: a new box, or a parameter, whose caller leaves the box
// to the callee.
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

    // Is argument `arg` of `ne` stored in a slot that holds its box?
    bool holdsArgument(const ast::NewExpr& ne, std::size_t arg) const;

    // The body that declares the box local `decl` stores it `stores` times in
    // such a slot. When the local has no release, because its box may outlive
    // it, one store hands the reference over: nothing else gives it back.
    void noteStores(const ast::Node* decl, int stores) {
        stores_[decl] = stores;
    }

private:
    // The slot that argument `arg` of `args` fills in a new `t`.
    static const sema::FieldSymbol* slotFor(
        const sema::TypeSymbol* t, const std::vector<ast::CallArgument>& args,
        std::size_t arg);
    // Does the inheritance clause of `t` pass `parameter` to a constructor
    // with a body (§22.10)? What that body stores takes no reference of its own,
    // so the source of the argument must not give one back.
    bool reachesConstructor(const sema::TypeSymbol* t,
                            const sema::Symbol* parameter) const;
    bool holdsBox(const sema::TypeSymbol* owner,
                  const sema::FieldSymbol* fs) const;
    // Does what `e` reads give its reference to the box back later, on its own?
    bool sourceReleases(const ast::Expr* e, int depth = 0) const;
    bool memberReleases(const sema::Symbol* member, int depth) const;
    // Do all bodies that a call of `member` can run return such a value?
    bool bodiesReturnReleased(const sema::Symbol* member, int depth) const;

    Emitter& em_;
    std::unordered_map<const ast::Node*, int> stores_;
};

}  // namespace bezel::codegen
