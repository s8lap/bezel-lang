#pragma once

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace llvm {
class Function;
}  // namespace llvm

namespace bezel::codegen {

// #9203 (§37.8, §36.1, v0.377): the second, private body of a method that
// returns a record it read out of a built-in dictionary.
//
// `d[k]` copies the record's bytes and takes no reference: the copy borrows the
// strings of the slot. A copy that leaves the dictionary's scope therefore names
// freed strings. The method's own function cannot take references for it,
// because most callers would never give them back. So such a method gets an
// OWNING FACE beside its function: the same body, whose `return` takes one
// reference to each string of the record before the scopes are disposed. Only a
// call whose result initializes a local that gives them back at its scope end
// runs it. Every other call, and every other module, runs the function.
//
// The class knows which methods have a face and which calls run one. The emitter
// lowers the bodies and takes the references.
class OwningReturnFaces {
public:
    explicit OwningReturnFaces(const sema::SemaContext& ctx) : ctx_(ctx) {}

    // The expression that the one `return` of `ms` (or its `=>` body) gives
    // back, when it reads a dictionary slot: `d[k]`, or a call of another such
    // method. Null for every other method.
    const ast::Expr* slotReadOf(const sema::MethodSymbol* ms) const;

    // Does `call` call such a method?
    bool callsSlotRead(const ast::CallExpr* call) const;

    // Is `read` a read of a slot of the dictionary `dict` that gives nobody else
    // access to `dict`? `dict[k]` is, and so is `Get(dict, k)` when the body of
    // `Get` is such a read of its parameter and nothing more. `operands` gets the
    // other expressions of `read`, which the caller has to judge.
    bool readsOnlySlotOf(const ast::Expr* read, const sema::Symbol* dict,
                         std::vector<const ast::Expr*>& operands) const;

    // The caller asks for the face of `call` before it lowers it. The lowering
    // of the call binds it if it can (`bind`), and `takeBound` tells the caller
    // whether it did: only then does the result hold references.
    void request(const ast::CallExpr* call) { requested_ = call; }
    bool requested(const ast::CallExpr* call) const {
        return call && requested_ == call;
    }
    llvm::Function* bind(const ast::CallExpr* call, sema::MethodSymbol* ms,
                         llvm::Function* function);
    bool takeBound(const ast::CallExpr* call) {
        requested_ = nullptr;
        return bound_.erase(call) != 0;
    }

    // The expression that the owning face `fn` returns; null when `fn` is no
    // owning face.
    const ast::Expr* returnOf(const llvm::Function* fn) const;

    // The method whose body the owning face `fn` holds; null when `fn` is no
    // owning face. The emitter finds the class of the body it lowers by the
    // body's function, and a face is not the method's registered function.
    const sema::MethodSymbol* methodOf(const llvm::Function* fn) const;

    // The faces made since the last call, whose bodies are still to be lowered,
    // in the order of their names.
    std::vector<std::pair<sema::MethodSymbol*, llvm::Function*>> takePending();

private:
    const ast::Expr* slotReadOf(const sema::MethodSymbol* ms, int depth) const;
    bool isSlotRead(const ast::Expr* e, const sema::TypeSymbol* record,
                    int depth) const;
    bool readsOnlySlotOf(const ast::Expr* read, const sema::Symbol* dict,
                         std::vector<const ast::Expr*>& operands,
                         int depth) const;
    const sema::MethodSymbol* calleeOf(const ast::CallExpr* call) const;

    const sema::SemaContext& ctx_;
    const ast::CallExpr* requested_ = nullptr;
    std::unordered_set<const ast::CallExpr*> bound_;
    std::unordered_map<const sema::MethodSymbol*, llvm::Function*> faces_;
    struct Face {
        const sema::MethodSymbol* method = nullptr;
        const ast::Expr* read = nullptr;
    };
    std::unordered_map<const llvm::Function*, Face> bodies_;
    std::vector<std::pair<sema::MethodSymbol*, llvm::Function*>> pending_;
};

}  // namespace bezel::codegen
