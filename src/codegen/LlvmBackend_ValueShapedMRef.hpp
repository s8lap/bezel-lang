#pragma once

// fix #9442 (§27.6 / §28.9, v0.360): is `ms` the member of a VALUE-SHAPED
// receiver — a record or a copyable choice — whose §27.6 reference form is
// the by-copy capture that takes its own reference on the receiver's
// runtime-managed payload?
//
// `receiverType` is the STATIC type of the receiver the member access reads
// (the target of the MemberAccessExpr). It is read for two facts the
// capture's own formation site reads the same way:
//   * it must name the DECLARING type of the member — the by-copy capture is
//     the receiver type's own layout, so a member reached through another
//     type is not this shape;
//   * it must be a VALUE-shaped type (a record or a copyable choice) — the
//     capture's own layout is that type's.
//
// fix #9483 (§7.4 / §22.6, v0.360): a NULLABLE receiver type is ADMITTED
// here. §7.4 (v0.360) is unambiguous: "Member access, method calls, and
// indexing on a nullable value are compile errors unless the compiler has
// narrowed it to non-null" — so a member access over a nullable value that
// sema ACCEPTED has a receiver the compiler HAS narrowed non-null, and §22.6
// (v0.360): "a read of a binding §7.4 has narrowed non-null is of its
// non-nullable type". The receiver's VALUE is therefore the PAYLOAD, and the
// capture is of the payload — the shape this predicate names.
//
// (The un-narrowed spelling is a COMPILE ERROR, so the admission above
// cannot be reached by an un-narrowed receiver: sema's §7.4 member-access
// gate rejects it before codegen runs. The DECLINE direction stays the safe
// one for everything else: a capture the analysis does not recognise is
// treated as an unowned alias, so the captured value's own release is
// withheld — the leak-over-UAF default.)
//
// WHY THE TWO SIDES CANNOT COME APART. A nullable VALUE-shaped type lowers to
// the tagged-optional `{i8 hasValue; T}` carrier (§7.2) — EVERY value of such
// a type has that shape, so the formation site's unwrap (the carrier of the
// receiver's own nullable type) always fires for a receiver this predicate
// admits: the capture really holds the PAYLOAD, and the capture's ownership
// (its own +1 and the cell's env disposer) is installed for it.
// fix #9442 (§27.6 / §28.9 / §35.4, v0.360): the §27.6 method reference over
// a VALUE-SHAPED receiver — a record, a copyable choice — is the ONE shape
// whose capture TAKES A REFERENCE OF ITS OWN.
//
// THE FACT. §27.6 (v0.359) binds a method reference over a value-shaped
// receiver "by copy for value-shaped receivers — a record, an enum, a
// copyable choice, …", and §9.4 (v0.340) says the same of a closure formed
// in the body: "a bound method reference over it (§27.6) — captures the fixed
// receiver value by copy, taken at the closure's formation into its heap
// capture cell (§27.5), as a bound reference captures a value-shaped
// receiver".
//
// A BY-COPY capture of a value that OWNS a runtime-managed reference (§28.9:
// a `string` payload) is a NEW holder of that reference: it takes its own +1
// at the formation and drops it at the capture cell's death. That is what
// makes the capture a DISCIPLINED ALIAS of the captured value rather than an
// unowned one — the twin of the lambda path's by-copy `this` capture (#6721)
// and of the `string`-receiver method-reference path (#7518).
//
// The capture site's own implementation is
// `LlvmBackend_Exprs.cpp`'s §27.6 method-reference formation (the fix #9442
// block), which retains the receiver's payload and installs a per-shape env
// disposer in the cell's envdtor slot.
//
// WHY THE PREDICATE LIVES HERE. Two escape analyses must agree with that
// lowering — they are the two that decide whether the CAPTURED value's own
// scope-end release stays armed:
//   * `StringEscapeWalker`'s record-call-result mode (LlvmBackend_Setup.cpp)
//     — the tracked RECORD local's receiver-taint;
//   * `ValueParamEscapeWalker` (LlvmBackend_Assign.cpp) — the callee-body
//     analysis that decides whether a by-value parameter outlives the call.
// Both must answer "is this member access a §27.6 method reference over a
// value-shaped receiver?" IDENTICALLY, or the capture's ownership and the
// escape analysis's verdict come apart — one copy, shared, the same
// discipline `LlvmBackend_CallBoundedDecl.hpp` follows for the §28.14
// call-bounded default.

#include <string_view>

#include "sema/SemaContext.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::codegen {

// fix #9492 (§27.6 / §28.9, v0.360): the SAME predicate, keyed on the
// member's OWN declaring type.
//
// WHY A SECOND ENTRY POINT. The receiver's STATIC TYPE is what the
// `isValueShapedMethodSymbol` entry point takes, and the receiver of the
// `this` / bare-member spelling has none: `this` carries no sema exprType
// (the receiver's type is recovered from the emitter's own receiver state —
// `thisReceiverTypeRef`), and the bare spelling has no receiver EXPRESSION at
// all (§9 "Value receivers are borrows": "a bare member read resolving to the
// receiver"). In that spelling the receiver's type IS the type the
// enclosing member is declared on — the member's own declaring type — so the
// declaring type answers the same question, and the ONE predicate stays ONE.
//
// `owner` is the receiver's type: the member's declaring type must be it.
inline bool isValueShapedMethodSymbolOf(const sema::MethodSymbol* ms,
                                        const sema::TypeSymbol* owner) {
    if (!ms || !ms->parent) return false;
    if (!owner) return false;
    // §27.6: the value-shaped receivers are a record and a copyable choice.
    // An ENUM has no runtime-managed payload at all, so it is not a shape
    // this predicate has to reason about.
    if (ms->parent->kind != ast::TypeDeclKind::Record &&
        ms->parent->kind != ast::TypeDeclKind::Choice)
        return false;
    // §25: an operator is always static, so it has no receiver to capture.
    if (ms->isOperator) return false;
    for (const auto& mod : ms->modifiers) {
        // A STATIC member has no receiver.
        if (mod == "static") return false;
        // A VIRTUAL / OVERRIDE / ABSTRACT member dispatches through a vtable
        // (§12.1 / §12.5): the reference's receiver is not this member's
        // `this`, so the by-copy capture of the declared type's value is not
        // the shape the formation site builds.
        if (mod == "virtual" || mod == "override" || mod == "abstract")
            return false;
    }
    // The receiver must be the member's own declaring type: the capture's
    // layout is that type's.
    return ms->parent == owner;
}

inline bool isValueShapedMethodSymbol(const sema::MethodSymbol* ms,
                                      const sema::TypeRef* receiverType) {
    if (!receiverType) return false;
    if (receiverType->kind != sema::TypeRef::Kind::Named) return false;
    return isValueShapedMethodSymbolOf(ms, receiverType->declaration);
}


// fix #9542 (§27.6 / §28.9 / §9 "Value receivers are borrows", v0.360): does
// INVOKING a §27.6 reference of function type `fnType` hand back NO alias of
// the payload its capture holds?
//
// Invoking the reference runs the named method with `this` bound to the
// CAPTURED copy (§9: a borrow of it). A result that is unit, a scalar or a
// non-null `string` carries no alias of that payload (a returned `string`
// carries its own reference: the method's `return` mints +1, #429 / #2196).
// A value-shaped or reference-typed result — `Dup(): N => this`, a record
// field of the receiver — is a RAW copy of the captured payload (§28.9: the
// copy mints no reference of its own), which IS the receiver's payload: once
// the capture cell and the receiver are both released, whoever kept the
// result holds an unowned alias — the heap-use-after-free of issue #9542.
//
// The ONE result test, read by every escape analysis that admits a §27.6
// reference or a lambda over a value-shaped receiver (the receiver, the
// by-value parameter and the caller's record local), so they cannot drift.
inline bool valueShapedMRefResultCarriesNoAlias(const sema::TypeRef* fnType) {
    if (!fnType || fnType->kind != sema::TypeRef::Kind::Function) return false;
    const sema::TypeRef* r = fnType->funcReturn;
    if (!r || r->kind == sema::TypeRef::Kind::Unit) return true;
    if (r->kind == sema::TypeRef::Kind::Primitive) {
        if (r->primitive == sema::PrimitiveType::String) return !r->nullable;
        return r->primitive != sema::PrimitiveType::None &&
               r->primitive != sema::PrimitiveType::Object;
    }
    // An ENUM is a scalar: it carries no runtime-managed payload.
    return r->kind == sema::TypeRef::Kind::Named && r->declaration &&
           r->declaration->kind == ast::TypeDeclKind::Enum;
}


// fix #9483 (§22.6, v0.360): the NON-NULLABLE form of a receiver's type —
// the type a §7.4-narrowed read is OF (§22.6: "a read of a binding §7.4 has
// narrowed non-null is of its non-nullable type"). It is the form the
// capture's OWNERSHIP is computed from: the capture's layout is the
// receiver type's own layout, and the nullable carrier's layout is the
// `{i8 hasValue; T}` WRAPPER, not the value.
//
// `ctx` mints the copy (a `TypeRef` is owned by the SemaContext). Returns
// `receiverType` unchanged when it is not nullable.
inline const sema::TypeRef* nonNullableReceiverType(
    sema::SemaContext& ctx, const sema::TypeRef* receiverType) {
    if (!receiverType || !receiverType->nullable) return receiverType;
    sema::TypeRef* nn = ctx.makeTypeRef();
    *nn = *receiverType;
    nn->nullable = false;
    return nn;
}

}  // namespace bezel::codegen
