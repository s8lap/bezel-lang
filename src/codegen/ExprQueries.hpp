#pragma once

// Questions about one expression, answered by its syntax and by what sema
// recorded for it. Nothing here reads lowering state.

#include <cstddef>

#include "ast/Node.hpp"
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

// §22.4: the type of the variable that the inline `out` argument at `pos` of
// `creation` declares: that of the constructor's parameter there. `created` is
// the type constructed. Null when it has no such constructor.
const sema::TypeRef* inlineOutRecipientType(const ast::NewExpr& creation,
                                            const sema::TypeRef* created,
                                            std::size_t pos,
                                            const sema::SemaContext& ctx);
}  // namespace bezel::codegen::expr_queries
