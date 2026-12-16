#pragma once

// The arity rule a MODULE-QUALIFIED type reference owes — §2.2's arity
// selection among a module's exported types, and Appendix C.1's arity error.
//
// fix #10446 (the EXPRESSION position) + fix #10485 (the TYPE position)
// (§2.2 / §2.7 rule 2 / §2.8.3 rule 3 / §14.1 / §22.12 / Appendix C.1,
// v0.361).
//
// §2.2 (v0.361): "Arity selects among the types rule 1 of §2.7 finds for an
// identifier: a reference resolves to the first, in that rule's order, whose
// arity its type-argument list fixes; where none has that arity, it resolves
// to the first of them and is Appendix C.1's arity error".
//
// §2.8.3 rule 3 makes a module's non-generic `Box` and its generic `Box<T>`
// TWO distinct types, so the qualified spellings `Lib.Box` and `Lib.Box<int>`
// must reach their OWN declarations, exactly as the bare spellings do.
//
// ONE rule, shared by the two positions a module-qualified type name can
// appear in:
//   * the EXPRESSION position — `ExprTC::resolveMemberAccess`'s three
//     module-prefix arms (the import-alias arm, the single-segment
//     module-name arm and the partial-module-path arm);
//   * the TYPE position — `Resolver::resolveNamed`'s import-alias arm and
//     module-prefix arm.
//
// It lives here, rather than beside either caller, so the two positions
// cannot disagree about WHICH export a qualified name reaches, nor about the
// text the arity error carries.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "sema/Symbol.hpp"
#include "support/Diagnostic.hpp"
#include "support/SourceLocation.hpp"

namespace bezel::sema {

// The export of `name` whose arity the reference fixes — §2.2's selection.
//
// `exported` is the named module's exported-type list
// (`SemaContext::importedTypesOf`), `name` the type name the reference
// spells, and `refArity` the arity the reference fixes: the size of its
// type-argument list (A.5 attaches the list to the LAST segment of the
// qualified name), 0 for a bare name.
//
// Returns the selected type, or null when the module exports no type of that
// name at all (the caller's "no public type" path).
inline TypeSymbol* selectExportedTypeByArity(
    const std::vector<TypeSymbol*>& exported, std::string_view name,
    std::size_t refArity) {
    TypeSymbol* first = nullptr;
    for (TypeSymbol* ts : exported) {
        if (!ts || ts->name != name) continue;
        if (!first) first = ts;
        if (ts->genericParams.size() == refArity) return ts;
    }
    // §2.2's fallback: where none of them has that arity, the reference
    // resolves to the FIRST of them — and is then Appendix C.1's arity
    // error, which the caller reports.
    return first;
}

// fix #7578 (§2.2 / §2.3 / §2.8.3 rule 3, v0.361): the same selection, over
// the CURRENT MODULE's own declarations — the LOCAL twin of
// `selectExportedTypeByArity`.
//
// §2.2's arity rule ("Arity selects among the types rule 1 of §2.7 finds for
// an identifier: a reference resolves to the first, in that rule's order, whose
// arity its type-argument list fixes; where none has that arity, it resolves
// to the first of them and is Appendix C.1's arity error") governs the
// module's OWN declarations too, and §2.8.3 rule 3 makes the arity part of a
// type's identity — so a module's non-generic `Box` and its generic `Box<T>`
// are TWO types, and a reference fixes one of them by its type-argument list.
//
// `children` is the module's declaration list (`ModuleSymbol::children`) in
// declaration order; `name` the type name the reference spells; `refArity`
// the arity the reference fixes — the size of its type-argument list, 0 for
// a bare name.
//
// The ORDER of the candidates is §2.7 rule 1's, which §2.2's arity rule
// preserves ("the first, in that rule's order, whose arity its type-argument
// list fixes"): the CURRENT MODULE's own declarations come before the
// always-available prelude names, which §2.3 says "stand in those rules where
// an imported bare name does" — and an imported bare name ranks below the
// current module's declarations. So the scan runs twice: the module's own
// declarations first, the prelude's second. A user's `class DayOfWeek<T>`
// (arity 1) therefore precedes the prelude's `enum DayOfWeek` (arity 0) in
// the order, while the ARITY match in either group is reached by the
// reference that fixes it.
//
// LOCAL types (§21.10) are skipped: they are per-declaration and their scope
// is a statement-block extent, which the callers decide — the type position
// tests the extent itself, and the expression position does not see them at
// all.
inline TypeSymbol* selectModuleTypeByArity(
    const std::vector<Symbol*>& children, std::string_view name,
    std::size_t refArity) {
    TypeSymbol* first = nullptr;
    for (int pass = 0; pass < 2; ++pass) {
        const bool preludePass = (pass == 1);
        for (Symbol* c : children) {
            auto* ts = dynamic_cast<TypeSymbol*>(c);
            if (!ts || ts->name != name) continue;
            if (ts->isLocalType) continue;
            if (ts->isSynthesizedPrelude != preludePass) continue;
            if (!first) first = ts;
            if (ts->genericArity == refArity) return ts;
        }
    }
    // §2.2's fallback: where none of them has that arity, the reference
    // resolves to the FIRST of them — and is then Appendix C.1's arity
    // error, which the caller reports.
    return first;
}

// The arity rule a MODULE-QUALIFIED type reference owes — the rule the
// UNQUALIFIED spelling already applies, so the two spellings cannot disagree:
//
//   * a reference that SUPPLIES type arguments must supply exactly the
//     declared number (§14.1 / Appendix C.1) — the resolver's
//     `checkExprTypeRefArity` says so for the bare spelling, with this
//     text;
//   * a BARE generic type name that reaches its static members must carry
//     its type arguments (§22.12 / #5185) — the static-member-access arm
//     says so for the bare spelling, with that text.
//
// `asStaticMemberReceiver` says the qualified name is the RECEIVER of an
// enclosing member access (`maTargetHint_` is the enclosing access's target
// pointer, set exactly while that target is visited) — the position §22.12's
// guard is about. A TYPE position is never that, so it passes false.
//
// Returns true when the reference's arity matches the selected type's, false
// when it reported the error.
inline bool checkQualifiedTypeArity(DiagnosticEngine& diags,
                                    const SourceSpan& span, const TypeSymbol* ts,
                                    std::size_t refArity,
                                    bool asStaticMemberReceiver) {
    if (ts->genericParams.size() == refArity) return true;
    if (refArity == 0 && asStaticMemberReceiver) {
        // §22.12 / §14.1 / #5185: a generic class's static members must be
        // accessed with explicit type arguments on the type name — each
        // instantiation has its own static state, so a bare name is
        // ambiguous and ill-formed. The TEXT is the unqualified spelling's,
        // verbatim: one rule, one message.
        diags.report(
            Severity::Error, span.begin,
            std::string("generic type `") + std::string(ts->name) +
            "` requires type arguments when accessing its static members — "
            "use `" + std::string(ts->name) +
            "<T>.` with the concrete type arguments (§22.12)");
        return false;
    }
    // §14.1 / Appendix C.1: every type reference supplies exactly the
    // declared number of type arguments — the type resolver's text, so one
    // rule has one message.
    diags.report(
        Severity::Error, span.begin,
        "generic-argument count does not match type's generic-parameter count");
    return false;
}

}  // namespace bezel::sema
