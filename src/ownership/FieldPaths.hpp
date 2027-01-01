#pragma once

// §39.2 *Field paths* and *What a field path freezes*, §39.3 *Use after a certain
// end* (v0.387, #7434). One member body is checked at a time: a block body, or the
// expression of an expression-bodied member. The block-bodied lambdas inside it are
// checked as bodies of their own. The implementation and the shape of the pass:
// src/ownership/Ownership_FieldPaths.cpp.

#include <cstddef>
#include <functional>
#include <memory>
#include <vector>

namespace bezel::ast {
struct Expr;
struct Stmt;
}
namespace bezel::sema {
class SemaContext;
struct TypeRef;
}

namespace bezel::ownership {

// What the pass asks the main ownership pass, so that the two cannot answer one
// question in two ways.
struct FieldPathQueries {
    // Whether it is PROVEN that a value of this type is, or holds, a borrow: the types
    // that §39.1 names as able to carry one ("a class or interface type, a function
    // type, or a borrow-bearing record, choice or inline array"), read after
    // substitution, and a move-only value, which a read lends in place (§15.3). Every
    // other type answers `false`: a value type that holds none, a bare type parameter
    // (its type argument decides, §39.2 *In a generic body*), and a type that the
    // compiler has no declaration or registry row for. Each place of the pass that
    // gives a value or a location a source asks this first.
    std::function<bool(const sema::TypeRef*)> holdsBorrow;
    // Whether the call hands over a freshly minted frame that
    // `common::producesFreshOwnedValue` does not name: the invocation of a function
    // value whose declared return type is mint-announcing (§36.4's announcement table,
    // row 2, the function-value cell). The result is owned, not a borrow.
    std::function<bool(const ast::Expr& call)> mintsFrame;
    // Whether argument `position` of the call or `new` expression is the recipient of
    // an `out owned` formal: the callee stores an owned value there, not a borrow
    // (§22.4; `MethodOwnership::outOwnedRecipient`).
    std::function<bool(const ast::Expr& call, std::size_t position)> givesOwned;
    // Whether argument `position` of the call or `new` expression binds a formal that
    // takes ownership: 1 where it does, 0 where the formal is known and does not, -1
    // where no formal list is known (`MethodOwnership::isImplicitOwned`).
    std::function<int(const ast::Expr& call, std::size_t position)> takesOwnership;
    // Which operands the result of the call may be a borrow of: §36.5 rows 4, 5, 7 and
    // 8, and *The sources an argument contributes*. `arguments` has one entry for each
    // argument as written. `known` is `false` where there is no signature to read.
    struct ResultSources {
        bool known = false;
        bool receiver = false;
        std::vector<bool> arguments;
    };
    std::function<ResultSources(const ast::Expr& call)> resultSources;
    // Whether the callee may invoke a closure passed as argument `position` before it
    // returns: the formal is call-bounded (§40.1) and the call mints no frame (§39.3).
    std::function<bool(const ast::Expr& call, std::size_t position)> callBounded;
    // Whether the `new` expression builds a record from its positional fields, by no
    // declared constructor: the value holds each argument as it is given.
    std::function<bool(const ast::Expr& made)> holdsItsArguments;
    // Whether the copy that the `with` expression makes keeps a borrow of the record it
    // copies: `false` where "the new values replace every field that can carry a
    // borrow" (§9.5), read at the type as instantiated with `holdsBorrow`'s predicate.
    std::function<bool(const ast::Expr& with)> withKeeps;
    // `false` where a parameter may bind the caller's storage (§7.4 *Stable locals*).
    bool allowParamRoots = true;
};

void checkFieldPaths(const std::vector<std::unique_ptr<ast::Stmt>>& body,
                     sema::SemaContext& ctx, const FieldPathQueries& queries);

// The body of an expression-bodied member, read as `return body;`.
void checkFieldPathsOfExpression(const ast::Expr& body, sema::SemaContext& ctx,
                                 const FieldPathQueries& queries);

} // namespace bezel::ownership
