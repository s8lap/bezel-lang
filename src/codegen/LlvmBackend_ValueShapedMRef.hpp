#pragma once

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

// fix #9442 (§27.6 / §28.9, v0.360): is `ms` the member of a VALUE-SHAPED
// receiver — a record or a copyable choice — whose §27.6 reference form is
// the by-copy capture that takes its own reference on the receiver's
// runtime-managed payload?
//
// `receiverType` is the STATIC type of the receiver the member access reads
// (the target of the MemberAccessExpr). It is read for two facts the
// capture's own formation site reads the same way:
//   * it must be NON-NULLABLE — a nullable receiver's reference form copies a
//     value whose presence is checked at the call, and the formation site's
//     own predicate declines it (`recvTy->nullable`);
//   * it must be the DECLARING type of the member — the by-copy capture is
//     the receiver type's own layout, so a member reached through another
//     type is not this shape.
//
// DECLINE (answer false) is always the safe direction for the escape
// analyses: a capture the analysis does not recognise is treated as an
// unowned alias, so the captured value's own release is withheld — the
// leak-over-UAF default.
inline bool isValueShapedMethodSymbol(const sema::MethodSymbol* ms,
                                      const sema::TypeRef* receiverType) {
    if (!ms || !ms->parent) return false;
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
    if (!receiverType) return false;
    if (receiverType->nullable) return false;
    if (receiverType->kind != sema::TypeRef::Kind::Named) return false;
    // The receiver must be the member's own declaring type: the capture's
    // layout is that type's.
    return receiverType->declaration == ms->parent;
}

}  // namespace bezel::codegen
