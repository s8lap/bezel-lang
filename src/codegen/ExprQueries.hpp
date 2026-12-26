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
// `e` without its `!` and `move` layers (§17.8), in either order.
const ast::Expr* peelMoveAndBang(const ast::Expr* e);
bool isNullLiteral(const ast::Expr* e);
// The operand whose value `e as T` and `e!` pass on, through any number of them.
const ast::Expr* throughAsAndBang(const ast::Expr* e);
bool collectionLiteralElementsAllFresh(const ast::CollectionLiteralExpr* lit);
const ast::CollectionLiteralExpr* degenerateCoalesceCollectionLiteral(const ast::Expr* init);
const ast::CollectionLiteralExpr* localInitCollectionLiteral(const ast::Expr* init);
bool calleeResolvedBySema(const ast::CallExpr& call, const sema::SemaContext& ctx);

// §27.1: the parameter that the argument at `pos` binds in a call through a
// function value. Null for a call of a method or of a builtin.
const sema::TypeRef::FuncParam* functionValueParam(const ast::CallExpr& call,
                                                   std::size_t pos,
                                                   const sema::SemaContext& ctx);

// §15.3: who disposes the slots of an owning inline array passed at parameter
// `idx` of `callee`, a member of `declarer`. `Callee`: its frame does, on every
// exit. `OnReturn`: a constructor that has returned disposed them or stored them in a
// field of its object; one that throws may have done neither (a field
// initializer or a chained constructor runs before the parameter is enrolled).
// `Unproven`: none of these is certain.
enum class InlineArrayArgOwner { Unproven, Callee, OnReturn };
InlineArrayArgOwner inlineArrayArgOwner(const ast::Member& callee,
                                        const sema::TypeSymbol* declarer,
                                        std::size_t idx,
                                        const sema::SemaContext& ctx);

// The constructor that `creation` calls: the one that sema resolved (§22.6),
// or by the number of arguments when sema left the choice open. `created` is
// the type constructed.
symbol_queries::ConstructorChoice calledConstructor(
    const ast::NewExpr& creation, const sema::TypeRef* created,
    const sema::SemaContext& ctx);

// Is the accessor that `e` reads or writes through certain to be one that
// someone wrote (§23.3)? Not the storage of an auto-property, of an object or
// static: the accessors of such a property, where it has any, are the
// compiler's. Not a property called through a slot either (§12.5, §11.2): the
// type that fills the slot may do so with an auto-property. Not an imported
// static property, whose record does not say which it is. An indexer has no
// such form (§23.4), so its accessor is a written one in every type.
bool goesThroughWrittenAccessor(const ast::Expr& e,
                                const sema::SemaContext& ctx);

// The value of the assignment `set` when a written setter may read it where
// it stands, with no reference of its own: `set` stores through a written
// accessor and the value names a local or a by-value parameter. Any other
// value would give its references back at the next full-expression
// boundary, and the receiver and the index of the target are lowered after
// the value: before the setter runs. Null otherwise.
const ast::Expr* setterValueReadInPlace(const ast::AssignmentStmt& set,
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
