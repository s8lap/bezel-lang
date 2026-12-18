#pragma once

// fix #10764 (§28.9 / §9.5, v0.362): the IDENTITY-CALL rule — a generic (or
// instance) method whose WHOLE BODY is its formal (`Id<T>(a: T): T => a`)
// hands the ARGUMENT back and mints NO reference of its own, so the call's
// result is the CALLER's own value (§28.3's *Bare-type-parameter returns*:
// a `T` the callee cannot see the type of gets no callee-minted reference).
//
// WHY IT IS ITS OWN HEADER.  Two consumers read the rule, and they must not
// drift: the ESCAPE WALK (LlvmBackend_Setup.cpp — the walk reads `Id<F>(e)`
// as `e` itself, so the argument's fate is the RESULT's fate) and the `with`
// STORE (LlvmBackend_Exprs2.cpp — the store's value IS the forwarded
// argument, and the store has to know that the value carries no reference of
// its own, because the reference the CALLER owns is discharged at the
// statement's end, K8.1 §28.3.11).  The header is small and included by
// those two translation units only, so it does not widen the rebuild the
// widely-included LlvmBackend_impl.hpp would.

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"

#include <string_view>

namespace bezel::codegen {

// fix #9592 (§28.9 / §28.14 / §28.3 / §28.3.5, v0.360): the ALIAS-RETURN
// body — a BLOCK-bodied callee whose body binds the formal to a local of its
// own and RETURNS that local (`var x := f; return x;`).
//
// §28.14 (v0.360) *The call-bounded default* admits "bound to locals" among
// the uses of a call-bounded callback, so the callee's own binding of the
// formal is legal; the RETURN is what hands the value back, and §28.3.5's
// *Bare-type-parameter returns* row 5 admits a return path that "supplies
// null or a borrow whose sources outlive the call — the receiver, a plain
// source parameter, or static storage" — the formal IS a plain source
// parameter, so the return of the alias is admitted.
//
// THE CALLEE KEEPS NOTHING OF THE FORMAL PAST THE CALL. The body is the
// binding and the return and nothing else — no store, no capture, no
// forward — and the alias local is a BORROW of the formal (§28.3.4: a local
// bound from a borrow is a borrow; §28.1: a function-typed parameter is
// always an unmodified borrow whose single reference belongs to the
// caller), so the callee mints no reference of its own and the RETURNED
// value is the CALLER's own value. MEASURED on the base (r30-c1 @
// 8af7f548b), the specialization's whole body is `mov %rdi,%rax ; ret` — the
// argument's own pointer, no retain and no release — so the caller's own +1
// is the caller's to discharge at its scope end (§28.9: every function-value
// holder releases exactly one reference).
//
// EVERYTHING ELSE FAILS CLOSED: a body with any other statement, an alias
// bound from anything but the formal, a returned name that is not the
// alias, a `using var` spelling, an alias whose declared type is not the
// formal's own type parameter, and a callee that is async / virtual /
// abstract / override / imported are all declined — the argument stays an
// ESCAPE, a leak, never an early release.
//

inline bool aliasReturnBodyFormal(const ast::MethodDecl& md,
                                  std::string_view* formalName,
                                  const ast::LocalDecl** aliasDecl) {
    if (md.stmts.size() != 2) return false;
    // LOCALDECL-ONLY: a §21.1 `const` alias (`const x := f; return x;`) is
    // declined: fails closed (leak, never an early release).
    const auto* ld = dynamic_cast<const ast::LocalDecl*>(md.stmts[0].get());
    if (!ld || ld->isUsing || ld->isAwaitUsing || !ld->initializer) return false;
    const auto* src =
            dynamic_cast<const ast::IdentifierExpr*>(ld->initializer.get());
    if (!src) return false;
    const auto* ret = dynamic_cast<const ast::ReturnStmt*>(md.stmts[1].get());
    if (!ret || !ret->value) return false;
    const auto* rv =
            dynamic_cast<const ast::IdentifierExpr*>(ret->value.get());
    if (!rv || rv->name != ld->name) return false;
    *formalName = src->name;
    *aliasDecl = ld;
    return true;
}

// fix #8743 (§22.2 / §14.1 / §28.9, v0.359): the argument a call hands
// straight back as its result, or null. The callee must be a user method,
// not async / virtual / abstract / override / imported, whose whole
// body is `=> x` (§22.2: the single expression "replaces the block") for a
// plain formal `x` declared at a bare METHOD-OWN type parameter `T` that is
// also the declared return type — `static method Id<T>(x: T): T => x;`. Such
// a call's value is the argument's own value, and the body keeps nothing: it
// stores, captures and forwards nothing but the result. So a function value
// passed there is held, after the call, only where the RESULT is held, and
// the closure escape walker reads `Id<F>(e)` as `e` itself (the
// forwarded-bind pass then decides `e`'s source from what the result does).
// The return type being a type parameter, not a function type, keeps the
// call out of isUserMethodClosureReturnCall: the bound local is never a
// producer candidate whose scope-end release would spend a reference the
// call did not mint (the expression-bodied generic is lowered inline by
// emitInlineGenericMethod, which mints none — MEASURED on 932e581ac: no
// retain and no release around `var g1 := Util.Id<F>(nn!)`). Positional
// arguments only, one per formal, none with a modifier; anything else is
// null (the caller keeps its conservative escape).
//
// fix #9578 (§14.1 / §28.3 / §28.9, v0.360): the callee need not be STATIC.
// An INSTANCE method of the same shape — `method Id<T>(x: T): T => x;` — hands
// its argument straight back just the same: the body is the formal and
// nothing else, so the result is the argument's own value and the receiver
// plays no part in it. The shape is the one issue #9578 names (a generic
// method instantiated at a FUNCTION type whose result is used as an
// `=` / `<>` operand), and the instance spelling leaked identically: the
// caller's local was classified an ESCAPE, so its scope-end
// `bz_closure_release` was never armed and the 64 B closure cell leaked
// (MEASURED: "SUMMARY: AddressSanitizer: 64 byte(s) leaked in 1
// allocation(s)" over the issue's 200 iterations).
//
// fix #9592 (§28.9 / §28.14 / §28.3 / §28.3.5, v0.360): the callee may also
// hand its argument back from a BLOCK body — `var x := f; return x;`, the
// ALIAS-RETURN shape (see `aliasReturnBodyFormal` above). The callee mints no
// reference of its own (the alias local is a BORROW of the formal, §28.3.4 /
// §28.1), so the returned value is the CALLER's own value and the caller's +1
// is the caller's to discharge at its scope end (§28.9). MEASURED on the base
// (r30-c1 @ 8af7f548b): the specialization's whole body is `mov %rdi,%rax ;
// ret` — the argument's own pointer, no retain, no release — while the
// caller's `main` carried ZERO `bz_closure_release` call sites, so the 64 B
// cell leaked once per scope ("SUMMARY: AddressSanitizer: 64 byte(s) leaked in
// 1 allocation(s)" over the issue's 200 iterations).
//
// fix #9593 (§28.9 / §28.3 / §28.3.5, v0.360): the RETURN SLOT may also be the
// NULLABLE form of the formal's own type parameter — `T?` — the same
// pass-through, because the PROOF is the CALLEE'S BODY and not the return
// slot's declared type: a callee whose whole body is the formal hands the
// argument back and keeps NOTHING of it past the call, whatever its return
// slot is declared to be.
//
// THE READING, RECORDED (lane contract §13). §28.3's *Set-erasing positions*
// reads "a … return slot … whose declared, pre-substitution type … is a bare
// type parameter, at an instantiation substituting a function type or `Object`,
// nullable or not, for it". Whether the "nullable or not" clause qualifies
// the SUBSTITUTION (the position's declared type is then `T?`, which is not a
// "bare type parameter" in the spec's own vocabulary — §28.3.8's depth-one
// bound names "a type parameter, bare, nullable or within a type argument") or
// the POSITION's declared type is NOT settled by this fix and is left to the
// next spec pass; THIS FIX DOES NOT DEPEND ON IT. Two readings that support
// the NULLABLE form are recorded for that pass: §28.3.5's announcement-table
// *Keying* strips nullability and names `T?` explicitly ("`Task?`,
// `IEnumerable<T>?`, `T?` qualify as their unstripped kinds"), and the
// compiler's own set-erasing classification (`MethodOwnership::
// queueSetErasingPosition`, src/ownership/Ownership_Checks.cpp) tests the
// RESOLVED type's kind and declaration, not its nullability.
//
// MEASURED on the base (r30-c1 @ 8af7f548b), the issue's own repro over 200
// iterations: "SUMMARY: AddressSanitizer: 64 byte(s) leaked in 1
// allocation(s)." — one 64 B cell, the method-reference cell `var r: (int) ->
// int := P;`, with the program's OUTPUT correct throughout. FROM THE IR:
// `main` never calls `bz$M.Program$GenN` (the expression-bodied generic is
// lowered inline, so the call mints no reference of its own) and `main`
// carried ZERO `bz_closure_release` call sites.
inline const ast::Expr* closureIdentityCallForwardedArg(
        const sema::SemaContext& ctx, const ast::CallExpr& call) {
    if (!call.callee) return nullptr;
    auto* ms = dynamic_cast<sema::MethodSymbol*>(ctx.exprSymbol(*call.callee));
    if (!ms || ms->isOperator || ctx.isImported(ms)) return nullptr;
    // SEAM-ACCESSOR: local-path cast — `ctx.isImported(ms)` returns early
    // above (an imported method's body is never reconstructed, and the answer
    // for it is null: the conservative escape)
    auto* md = dynamic_cast<const ast::MethodDecl*>(ms->decl);
    if (!md || !md->returnType || md->returnOwned ||
        md->genericParams.empty())
        return nullptr;
    for (auto mod : md->modifiers)
        if (mod == "async" || mod == "virtual" || mod == "abstract" ||
            mod == "override")
            return nullptr;
    // The formal the callee hands back, by NAME: the whole body of an
    // expression-bodied callee (`=> f`), or — fix #9592 — the formal an
    // alias-returning block body binds and returns.
    std::string_view returnedName;
    const ast::LocalDecl* aliasDecl = nullptr;
    if (md->bodyKind == ast::MethodBodyKind::Expression) {
        auto* body =
                dynamic_cast<const ast::IdentifierExpr*>(md->exprBody.get());
        if (!body || !body->typeArgs.empty()) return nullptr;
        returnedName = body->name;
    } else if (md->bodyKind == ast::MethodBodyKind::Block) {
        // fix #9592: the ALIAS-RETURN body.
        if (!aliasReturnBodyFormal(*md, &returnedName, &aliasDecl))
            return nullptr;
    } else {
        return nullptr;
    }
    auto bareOwnParam = [&](const ast::Type& t) -> std::string_view {
        if (t.kind != ast::TypeKind::Named || !t.name || t.nullable ||
            t.name->parts.size() != 1 || !t.genericArgs.empty())
            return {};
        for (const auto& gp : md->genericParams)
            if (gp.name == t.name->parts.front()) return gp.name;
        return {};
    };
    // fix #9593 (§28.9 / §28.3 / §28.3.5, v0.360): the RETURN SLOT may be the
    // NULLABLE form of the formal's own type parameter (`T?`); the FORMAL
    // itself stays a BARE type parameter (the base's rule, unchanged).
    auto ownTypeParam = [&](const ast::Type& t) -> std::string_view {
        if (t.kind != ast::TypeKind::Named || !t.name ||
            t.name->parts.size() != 1 || !t.genericArgs.empty())
            return {};
        for (const auto& gp : md->genericParams)
            if (gp.name == t.name->parts.front()) return gp.name;
        return {};
    };
    std::size_t pidx = md->params.size();
    for (std::size_t j = 0; j < md->params.size(); ++j)
        if (md->params[j].name == returnedName) { pidx = j; break; }
    if (pidx >= md->params.size()) return nullptr;
    const ast::Param& p = md->params[pidx];
    if (!p.modifier.empty() || !p.type) return nullptr;
    const std::string_view tp = bareOwnParam(*p.type);
    if (tp.empty() || tp != ownTypeParam(*md->returnType)) return nullptr;
    // fix #9592: the alias local's DECLARED type, when it carries one, must be
    // the formal's own type parameter — the alias names the SAME value, so a
    // local declared at another type is not this shape (declined).
    if (aliasDecl && aliasDecl->type &&
        bareOwnParam(*aliasDecl->type) != tp)
        return nullptr;
    if (call.args.size() != md->params.size()) return nullptr;
    for (const auto& a : call.args)
        if (!a.name.empty() || !a.modifier.empty() || a.isDiscard || !a.value)
            return nullptr;
    return call.args[pidx].value.get();
}

}  // namespace bezel::codegen
