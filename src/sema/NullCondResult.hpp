#pragma once

// The RESULT TYPE of a null-conditional invocation — one rule, two spellings.
//
// §7.6 (v0.377), verbatim: "The result type is nullable (or `()` for
// procedure-typed values)." §7.5 (v0.377, ruling at #11380) takes over the
// same words for the `?.` chain: "Where the last member of a `?.` chain has
// the result `()`, the chain has the type `()`."
//
// The two spellings are the SAME rule, so they read it from ONE place:
//
//   `user?.Log("x")` — `Log` declares no result → `()`.
//   `o?.Dispose();`  — `Dispose` declares no result → `()`.
//   `h?("x")`       — `h: ((string) -> ())?` → `()`.
//   `user?.Age()`   — `Age(): int` → `int?`.
//   `f?(1)`         — `f: ((int) -> int)?` → `int?`.
//   `b?.Get()`      — `Get(): T` in a generic body → `T?` (the declared
//                     result is `T`, not `()` — §7.5's rule reads the
//                     DECLARED result).
//
// The rule reads the DECLARED result of the invoked member / callee:
//
//   declared `int`  → `int?`   (the §7.5 lift)
//   declared `int?` → `int?`   (already nullable — the lift is a no-op)
//   declared `()`   → `()`     (a procedure-typed callee — §7.6's
//                                "(or `()` for procedure-typed values)")
//   declared `()?`  → `()?`    (a declared `()?` KEEPS its type)
//
// WHY THE PROCEDURE EXEMPTION EXISTS. §4.7 says of `()?`: "it is rarely
// useful" — a nullable `()` value tells the caller nothing. The same
// reasoning §7.6 states for the `?(args)` spelling: a procedure-typed callee
// yields `()`, and there is no "nullable void" value to carry. So the
// `?.` member path and the `?(args)` path answer the same question the
// same way, and a program that calls a procedure through `?.` in statement
// position draws no §21.9 discarded-result warning.
//
// The NULL CHECK is unchanged by any of this (§7.5): a null receiver still
// skips the call and its arguments.

#include "sema/SemaContext.hpp"  // SemaContext::makeTypeRef
#include "sema/TypeRef.hpp"      // TypeRef

namespace bezel::sema {

// The §7.5 / §7.6 result type of a null-conditional invocation whose
// DECLARED result is `declared`. Returns a fresh TypeRef owned by `ctx`.
//
// A null `declared` yields null — the caller has no result to record.
inline TypeRef* nullCondInvocationResult(SemaContext& ctx,
                                         const TypeRef* declared) {
    if (!declared) return nullptr;
    // §7.6: "The result type is nullable (or `()` for procedure-typed
    // values)." A procedure-typed callee DECLARES the result `()` — the
    // result is `()`, not `()?`: there is no "nullable void" value to
    // materialize.
    if (declared->kind == TypeRef::Kind::Unit && !declared->nullable)
        return ctx.makeTypeRef(*declared);
    // A declared `()?` KEEPS its type: the §7.5 lift is a no-op for an
    // already-nullable result, and the procedure exemption above reads the
    // DECLARED result — `()` — not its nullable form.
    if (declared->nullable) return ctx.makeTypeRef(*declared);
    TypeRef* nn = ctx.makeTypeRef(*declared);
    nn->nullable = true;
    return nn;
}

}  // namespace bezel::sema
