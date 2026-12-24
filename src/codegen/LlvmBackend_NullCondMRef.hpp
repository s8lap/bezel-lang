#pragma once

// fix #10431 (§7.1 / §7.5 / §9.2 / §11.2 / §14.1 / §14.2 / §26.5 / §27.6,
// v0.361): the `?.` §27.6 METHOD REFERENCE's RECEIVER gate — the ONE
// predicate the FORMATION (LlvmBackend_Exprs.cpp's `ncmref` arm) and the
// PRODUCER ADMISSION (LlvmBackend_Setup.cpp's `isPlusOneClosureProducer`)
// read, so the two cannot drift.
//
// WHY THE GATE EXISTS. §7.5 (v0.361): "`x?.M` returns null if `x` is null;
// otherwise it performs the access" — the `?.` spelling forms the §27.6
// reference in the NON-NULL arm, so the receiver's SHAPE decides what that
// arm builds: a reference receiver is a POINTER (captured by reference,
// §27.6), a nullable VALUE receiver is the tagged-optional `{i8 hasValue; T}`
// carrier (§7.1: a `?` suffix produces the nullable form), and a VALUE
// receiver — a record, a choice or an enum at the instantiation — is never
// null and is captured BY COPY (§27.6). The gate admits the receiver shapes
// the arm knows how to form.
//
// fix #10431: the gate reads the receiver's CONCRETE type at the active
// instantiation (§14.1) — a bare type parameter `T` resolved through the
// monomorphization — NOT the body's own type. §14.2 (v0.361): "Inside the
// generic body, T's surface includes IFoo's members, regardless of which
// conformance category T belongs to; the body cannot tell whether T was
// satisfied by a class, a record, an enum, an interface, a primitive, or
// another type parameter, and does not need to." — so the body's own `T`
// (which has NO declaration) is not the receiver's shape: the gate read it
// and DECLINED, the #2434 zero-init degradation left the local's slot at a
// NULL function value, and the call through it SEGFAULTED.
//
// The member's declaring kind must be the receiver's own kind, or an
// INTERFACE the receiver implements — §11.2 (v0.361): "A class implements an
// interface implicitly: by declaring matching public members" — and a VALUE
// kind's own member is reached STATICALLY (§9.2: the value kinds are
// implicitly sealed and "such members are always dispatched statically") —
// the two shapes the `.` spelling builds for the same receiver (§27.6: "the
// member resolved on the value exactly as the call `v.Scaled()` is").

#include "sema/SemaContext.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::codegen {

// `emitMs` is the member the `?.` reference forms (the chosen overload's
// MethodSymbol); `concreteRecvTy` is the receiver's CONCRETE type at the
// active instantiation (§14.1) — `Emitter::resolveTypeParamRef` answers it.
// Returns true when the `?.` arm forms the reference for this receiver.
inline bool nullCondMethodRefReceiverOk(
    const sema::MethodSymbol* emitMs, const sema::TypeRef* concreteRecvTy) {
    // An extension member is not formed here, a built-in type's method is
    // (#10910), whatever the kind of its receiver.
    if (emitMs && emitMs->builtinAdapter) return true;
    if (emitMs && emitMs->extensionDecl) return false;
    if (!emitMs || !emitMs->parent || !concreteRecvTy ||
        concreteRecvTy->kind != sema::TypeRef::Kind::Named ||
        !concreteRecvTy->declaration)
        return false;
    const ast::TypeDeclKind rk = concreteRecvTy->declaration->kind;
    if (rk != ast::TypeDeclKind::Class &&
        rk != ast::TypeDeclKind::Interface &&
        rk != ast::TypeDeclKind::Record)
        return false;
    const ast::TypeDeclKind mk = emitMs->parent->kind;
    return mk == rk ||
           (mk == ast::TypeDeclKind::Interface &&
            (rk == ast::TypeDeclKind::Class ||
             rk == ast::TypeDeclKind::Record));
}

}  // namespace bezel::codegen
