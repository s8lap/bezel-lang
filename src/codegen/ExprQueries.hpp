#pragma once

// Questions about one expression, answered by its syntax and by what sema
// recorded for it. Nothing here reads lowering state.

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"

namespace bezel::codegen::expr_queries {
const ast::Expr* peelPostfixBang(const ast::Expr* e);
bool isNullLiteral(const ast::Expr* e);
bool collectionLiteralElementsAllFresh(const ast::CollectionLiteralExpr* lit);
const ast::CollectionLiteralExpr* degenerateCoalesceCollectionLiteral(const ast::Expr* init);
const ast::CollectionLiteralExpr* localInitCollectionLiteral(const ast::Expr* init);
bool calleeResolvedBySema(const ast::CallExpr& call, const sema::SemaContext& ctx);
}  // namespace bezel::codegen::expr_queries
