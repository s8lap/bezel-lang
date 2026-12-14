// fix #10721 (fix #10708, spec §14.2 *Interface conformance* rule 1, §14.1
// *Instantiation and its site*, §14.5 *Constraints*, stdlib §4.8 / §4.1 /
// §4.12, v0.361): the arity-2 built-in map's ELEMENT type was a
// USE-AFTER-FREE, and the compiler SEGFAULTED on a program the base compiles,
// links and runs.
//
// THE DEFECT
// ==========
// fix #10708 modelled the arity-2 built-in maps in the ONE table that models
// the standard library's collection-to-interface relation
// (`builtinInterfaceAncestors`, sema/BuiltinInterfaceAncestors.hpp):
//
//   Dictionary<K,V>       : ICollection<DictionaryEntry<K,V>>        (stdlib §4.8)
//   SortedDictionary<K,V> : IReadOnlyCollection<DictionaryEntry<K,V>>  (stdlib §4.17)
//
// The arity-2 row MANUFACTURES the element type — a declaration-less Named
// ref named "DictionaryEntry" carrying the receiver's own K and V — and every
// arity-1 row REUSES the receiver's own T. That difference is invisible until
// the ref is PUBLISHED.
//
// The publication: `unifyArgSubst` (ExprTypecheck_Calls.cpp) reads the
// argument's `IEnumerable<...>` instantiation out of the table and binds the
// parameter's type argument to the table's ELEMENT ref — a pointer INTO the
// table walk's OWNER vector. That vector is a LOCAL of `unifyArgSubst`, and
// it dies when `unifyArgSubst` returns, while the substitution map it wrote
// into (`argSubst` → the `ExprTC` member maps `genericCallInference_` /
// `bareNullTargetPending_`, and every type substituted from them) OUTLIVES it.
// The published pointer was left DANGLING, and the compiler crashed reading
// it (`containsMethodTypeParam` recursed on the freed ref until the stack was
// exhausted → SIGSEGV, exit 139).
//
// WHY EVERY SWEEP MISSED IT. The crash needs the INTERSECTION of two facts:
// (a) an ARITY-2 map receiver — an arity-1 receiver reuses its own T, which
// is owned elsewhere, so it never dangles; and (b) a GENERIC METHOD — the
// generic call's inference path is the one that PUBLISHES the element into
// the substitution map. A `Dictionary<int,int>` at a PLAIN bound does NOT
// crash (nothing publishes the element), and a `Dictionary<int,int>` passed to
// a NON-GENERIC method does not crash either (no inference, no publication).
// Only the two together dangle.
//
// THE FIX
// ========
// The element type is CONTEXT-owned: the ONE shared builder
// (`dictionaryEntryElementTypeOf`, sema/DictionaryElem.hpp) allocates it with
// `ctx.makeTypeRef()` — "Returned pointer is stable for the lifetime of the
// context" — and the §26.5 table, the entry-shaped member check
// (`dictionaryEntryElementType`, sema/DictionaryElem.hpp) and the `for`-in
// element inference (sema/ForElem.hpp) all read that ONE builder, so all
// three readers see ONE element type.
//
// WHY THE CONTEXT OUTLIVES THE MAP. The substitution map lives in an `ExprTC`
// PASS (`ExprTC tc(ctx); tc.run(src);` in `typecheckExpressions`), and the
// `SemaContext` is the caller's — it outlives the pass, and it owns every
// type substituted from that map (`substituteReturnType` allocates its result
// with `ctx_.makeTypeRef(*declared)`), so the element the map names stays
// valid for every later reader, including codegen.
//
// THE ROW
// =======
// One row, and it is the INTERSECTION: a `Dictionary<int,int>` passed to a
// GENERIC METHOD (`Helpers.Take<T>(xs: IEnumerable<T>)`).
//
// The oracle is the COMPILED AND RAN one, NOT "no diagnostic": a crashing
// compiler produces NO diagnostic of its own, so a row that asserted only the
// absence of a diagnostic would be VACUOUS — it would pass on the crashing
// base. This row therefore asserts that the program was compiled, that it
// RAN, that it exited 0, and that it printed — 200 times, so "it did not run"
// is an observation and not a tautology.
//
// RED on the base (88e71f247): the compiler SEGFAULTS while checking the
// call, so `ran` stays false and the program never prints. GREEN with the
// fix: the program compiles, links, runs and prints "ok" 200 times.
//
// The ADMITTED reading is the spec's own: `Dictionary<int, int>` lists
// `ICollection<DictionaryEntry<int, int>>` (stdlib §4.8), which extends
// `IReadOnlyCollection<…>` (stdlib §4.1), which extends
// `IEnumerable<DictionaryEntry<int, int>>` (stdlib §4.12) — so it CONFORMS to
// `IEnumerable<T>` with T bound to `DictionaryEntry<int, int>` (§14.1), and
// the call is ADMITTED.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// How many times `needle` occurs in `hay`.
std::size_t countOccurrences(const std::string& hay, const char* needle) {
    std::size_t n = 0;
    for (std::size_t at = hay.find(needle); at != std::string::npos;
         at = hay.find(needle, at + 1))
        ++n;
    return n;
}

}  // namespace

// ============================================================================
// The INTERSECTION row — a `Dictionary<int, int>` passed to a GENERIC METHOD.
//
// RED on 88e71f247 BY CRASHING (the compiler segfaults; `ran` stays false and
// nothing is printed), GREEN with the fix (the program compiles, links, runs,
// exits 0 and prints "ok" 200 times).
// ============================================================================

// per §14.2 rule 1 and §14.1 *Instantiation and its site* (v0.361), §14.5
// *Constraints*, stdlib §4.8 / §4.1 / §4.12, fix #10721 (fix #10708)
BEZEL_TEST(builtin_generic_arity2_element_lifetime_10721,
           generic_method_call_site_admits_a_dictionary_of_int) {
    auto r = runAot(R"(module Conf;
import System;
public class Helpers
  public static method Take<T>(xs: IEnumerable<T>): int
    return 0;
  end Take;
end Helpers;
public class Program
  public static method Main(): int
    var d := new Dictionary<int, int>();
    var n := Helpers.Take(d);
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
    return 0;
  end Main;
end Program;
)");
    // A CRASHING compiler is not a diagnostic: the base's segfault leaves no
    // diagnostic of its own, so the load-bearing assertions are the ones
    // below — the program COMPILED (no error), RAN, exited 0 and PRINTED.
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(countOccurrences(r.stdoutText, "ok"), 200u);
}
