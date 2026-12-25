#pragma once

// Questions about one expression, answered by its syntax and by what sema
// recorded for it. Nothing here reads lowering state.

#include <cstddef>

#include "ast/Node.hpp"
#include "codegen/SymbolQueries.hpp"
#include "sema/SemaContext.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::codegen::expr_queries {
const ast::Expr* peelPostfixBang(const ast::Expr* e);
bool isNullLiteral(const ast::Expr* e);
bool collectionLiteralElementsAllFresh(const ast::CollectionLiteralExpr* lit);
const ast::CollectionLiteralExpr* degenerateCoalesceCollectionLiteral(const ast::Expr* init);
const ast::CollectionLiteralExpr* localInitCollectionLiteral(const ast::Expr* init);
bool calleeResolvedBySema(const ast::CallExpr& call, const sema::SemaContext& ctx);

// §27.1: the parameter that the argument at `pos` binds in a call through a
// function value. Null for a call of a method or of a builtin.
const sema::TypeRef::FuncParam* functionValueParam(const ast::CallExpr& call,
                                                   std::size_t pos,
                                                   const sema::SemaContext& ctx);

// The constructor that `creation` calls: the one that sema resolved (§22.6),
// or by the number of arguments when sema left the choice open. `created` is
// the type constructed.
symbol_queries::ConstructorChoice calledConstructor(
    const ast::NewExpr& creation, const sema::TypeRef* created,
    const sema::SemaContext& ctx);

// §22.4: the type of the variable that the inline `out` argument at `pos` of
// `creation` declares: the variable's own type, else that of the parameter of
// the called constructor there. Null when there is no such constructor.
const sema::TypeRef* inlineOutRecipientType(const ast::NewExpr& creation,
                                            const sema::TypeRef* created,
                                            std::size_t pos,
                                            const sema::SemaContext& ctx);

// fix #7114 (round 2, §23.4): the index expression in a RECEIVER position —
// the target of a member access, of a call, of another index — or null.
//
// A receiver CHAIN is walked, so `x[0].V.W` finds the index at its root.
// An index expression that is a VALUE (`x[0]` on its own) is NOT in receiver
// position: the collection path lowers it, and the §23.4 question is asked
// there.
const ast::IndexExpr* indexExprInReceiverChain(const ast::Expr* e);
}  // namespace bezel::codegen::expr_queries
