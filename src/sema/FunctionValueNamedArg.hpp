#pragma once

// §27.1's refusal of the NAMED-ARGUMENT form at a call through a
// function-typed value — ONE check for BOTH call forms.
//
// §27.1 (v0.377), verbatim:
//
//   "A call through a function-typed value admits no named argument
//    (#4085). The named form (`Identifier :=`, §22.5) at an invocation
//    whose callee is a function-typed value — a parameter, local, field, or
//    property of function type, or any expression of one — is a compile
//    error naming this rule, at the plain invocation form and at the
//    null-conditional form `e?(…)` over a nullable function type (§27.2,
//    §27.7) alike: the treatment §23.5 gives an index position, for the
//    same reason — the names a function type may declare are documentation,
//    not caller-bindable surface, and a function type declares no defaults,
//    so §22.5's optional-parameter and named-binding machinery is never
//    reached. The form is rejected, not bound by position: a name accepted
//    and then ignored could spell one binding and perform another
//    (`caller(b := 2, a := 100)` against `(a: int, b: int) -> int` read as
//    a swap and ran as `caller(2, 100)`)."
//
// §27.7 (v0.377) states the same for the two call forms: "Both forms are
// positional: the named-argument form is not admitted at a call through a
// function-typed value (§27.1)."
//
// THE TWO CALL FORMS.
//
//   g(x := 1)     — the PLAIN invocation form: a `ast::CallExpr` whose
//                    callee is a function-typed value.
//   g?(x := 1)    — the NULL-CONDITIONAL form (§7.6): a
//                    `ast::NullCondCallExpr` whose callee is a function-
//                    typed value. The `?(` spelling is §7.6's ONE spelling
//                    for invoking a NULLABLE function value; §27.7 gives
//                    it the same positional-only rule as the plain form.
//
// The rule is ONE rule, so it is checked in ONE place: both call sites ask
// `rejectNamedArgsAtFunctionValueCall` below, and the diagnostic TEXT is
// built there too — the two forms cannot drift apart.
//
// WHAT IS NOT REJECTED. A call whose callee is a METHOD or a CONSTRUCTOR
// keeps §22.5's named-argument form (`obj?.M(a := 1, b := 2)` binds by
// name — §22.5), and §27.1's rule is about the call THROUGH A FUNCTION-
// TYPED VALUE only. A method reference taken as a value (`var f: (int) ->
// int := H.M;`) IS a function-typed value, and calling IT is the §27.1
// case.

#include <string>
#include <vector>

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"
#include "support/Diagnostic.hpp"

namespace bezel::sema {

// The function type of a call's CALLEE, when the callee is a function-typed
// VALUE and not a method or a constructor.
//
// Returns null when the callee is a method / constructor (§22.5's named form
// applies there) or when the callee is not function-typed at all.
//
// The callee may be any EXPRESSION of function type (§27.1: "a parameter,
// local, field, or property of function type, or any expression of one") —
// a local, a parameter, a field, a property, an indexed element, a call
// result, an imported member, a parenthesised callee. The read is the
// callee node's own resolved type, with the local / parameter DECLARED type
// as the fallback (the same fallback `typeCall` reads, so the plain form and
// the null-conditional form answer the same question).
inline TypeRef* functionValueCalleeType(SemaContext& ctx,
                                         const ast::Expr* callee) {
    if (!callee) return nullptr;
    Symbol* sym = ctx.exprSymbol(*callee);
    // §22.5 owns the named form at a method / constructor call — §27.1's
    // rule is about the call THROUGH A FUNCTION-TYPED VALUE.
    if (dynamic_cast<MethodSymbol*>(sym) ||
        dynamic_cast<ConstructorSymbol*>(sym))
        return nullptr;
    if (TypeRef* ft = ctx.exprType(*callee))
        if (ft->kind == TypeRef::Kind::Function) return ft;
    if (auto* loc = dynamic_cast<LocalSymbol*>(sym)) return loc->declType;
    if (auto* par = dynamic_cast<ParameterSymbol*>(sym))
        return par->declType ? ctx.resolvedType(*par->declType)
                             : par->resolvedDeclType;
    return nullptr;
}

// §27.1 (v0.377): reject the named-argument form at a call through a
// function-typed value. One diagnostic per offending argument, so each name
// carries its own line and column.
//
// `fallback` is the location of the call itself, used for an argument that
// carries no value expression.
inline void rejectNamedArgsAtFunctionValueCall(
    SemaContext& ctx, const ast::Expr* callee,
    const std::vector<ast::CallArgument>& args, SourceLocation fallback) {
    if (!functionValueCalleeType(ctx, callee)) return;
    for (const auto& a : args) {
        if (a.name.empty()) continue;
        ctx.diagnostics().report(
            Severity::Error,
            a.value ? a.value->span.begin : fallback,
            "the named-argument form `" + std::string(a.name) +
                " := \xE2\x80\xA6` is not admitted at a function-value "
                "call site \xE2\x80\x94 calls are positional: a "
                "function-type's parameter names are "
                "declaration-internal, not caller-bindable API "
                "surface (\xC2\xA7""27.1). Drop the `" +
                std::string(a.name) +
                " := ` prefix and pass the argument positionally "
                "(\xC2\xA7""27.1)");
    }
}

}  // namespace bezel::sema
