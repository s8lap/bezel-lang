// Module — §15.4 / §22.4 / #10573: a COLLECTION LITERAL passed as an EXPLICIT
// argument to an IMPORTED constructor lowers, and the imported constructor's
// body runs.
//
// THE RULE.
//
// §15.4 (v0.361), *Collection literals*: "A collection literal has no
// standalone type. It is well-typed only in a context that provides the
// target type" — and the PARAMETER's declared type is that context, so the
// literal must be MATERIALIZED against it.
//
// §22.4 (v0.361), *Constructor calls*: an imported constructor is called with
// the same arguments a same-module constructor is called with; §2.8.2's
// library-import rule makes the module boundary transparent.
//
// THE DEFECT (#10573, MEASURED on the base `r30-c1` @ `9582973cf`, two
// modules, a real `bezelc -c` + `bezelc --import lib.o`): the construction did
// not lower at all —
//
//   main.bzl:6:24: warning: internal: no constructor call could be lowered for
//   this imported type, so the constructor body will not run and every field
//   it assigns keeps its default (degraded to a default-initialized instance)
//   — #2658
//
// exit 0, and the program printed `0` where it must print `2`.
//
// THE SAME construction with the literal bound to a VARIABLE printed `2`, and
// the SAME construction with a SCALAR literal argument printed `7` — so the
// defect is the collection literal in the ARGUMENT POSITION, not the argument
// and not the constructor.
//
// THE ROOT CAUSE. `Emitter::emitNewExpr`'s imported-constructor block
// (src/codegen/LlvmBackend_Exprs2.cpp) evaluates the call's arguments with a
// hand-rolled loop — an imported constructor has no reconstructed AST, so
// `buildOrderedArgs` cannot run — and abandons the whole call when one
// argument does not lower:
//
//   if (!v) { ok = false; break; }
//
// A collection literal has no standalone type (§15.4) and that loop supplied
// no target type for it, so `lowerExpr` returned null and the call was
// abandoned. The imported-METHOD argument loop does not have this shape — it
// lowers its arguments through `lowerCall`, which supplies the formal's
// declared type as the literal's target type (the #5309 rows in
// tests/module/imported_callee_literal_arg_and_ienumerable_5309_5308_test.cpp).
//
// THE FIX. The imported-constructor argument loop gets the same target type
// the imported-method loop has: the formal's declared type
// (`sema::formalParamResolvedType(cs, ai)`), and the literal is materialized
// through the ONE shared helper the §22.5 default channels use
// (`Emitter::importedCollectionLiteralForFormal`, #10554 / #10559) — the same
// `materializeCollectionLiteralForArg` the same-module twin's EXPLICIT
// argument goes through, with the same §28.3 ownership rules.
//
// ⚠ Every row is RED on the base. The SAME-MODULE twins of these programs
// (green on the base — they are what the imported programs must agree with)
// are conformance-corpus candidates, not gtest rows (lane contract §7).
//
// The harness is the shared multi-module one (`runAotModules`,
// `tests/support/aot_support.hpp`, #6379); the build order is derived from
// the modules' own `import` declarations.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

namespace bezel::module {

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The dependency: IMPORTED classes whose EXPLICIT constructors take a
// collection-literal argument in the shapes §15.4 admits — an ARRAY (the
// sequence form), a DICTIONARY (the `:` form — A.7 `CollectionLiteral`), an
// INLINE ARRAY (§15.1's `[N]T`, a VALUE type built IN PLACE), an EMPTY
// literal, and an `owned` formal (§22.3: the callee discharges it).
//
// Every constructor ASSIGNS its parameter to a field, so a row that observes
// the field observes that the constructor BODY RAN — the defect's headline.
//
// The NESTED literal (`[[1, 2], [3]]` against `Array<Array<int>>`) is
// deliberately NOT covered here: it leaks its inner arrays, and that leak is
// PRE-EXISTING and already filed (#7053) — the SAME-MODULE twin leaks it
// identically (73 600 B / 800 allocations over 200 constructions), so this
// lane's fix does not cause it and does not fix it.
const char* kLib =
    "module LibArg; "
    "public class C "
    "  private _xs: Array<int>; "
    "  public constructor(xs: Array<int>) "
    "    _xs := xs; "
    "  end constructor; "
    "  public method Get(): int "
    "    return _xs.Count; "
    "  end Get; "
    "  public method First(): int "
    "    return _xs[0]; "
    "  end First; "
    "  public method Bump(): int "
    "    _xs.Add(99); "
    "    return _xs.Count; "
    "  end Bump; "
    "end C; "
    "public class D "
    "  private _d: Dictionary<string, long>; "
    "  public constructor(d: Dictionary<string, long>) "
    "    _d := d; "
    "  end constructor; "
    "  public method Get(): int "
    "    return _d.Count; "
    "  end Get; "
    "end D; "
    "public class I "
    "  private _i: [3]int; "
    "  public constructor(i: [3]int) "
    "    _i := i; "
    "  end constructor; "
    "  public method Get(): int "
    "    return _i[2]; "
    "  end Get; "
    "end I; "
    "public class E "
    "  private _e: Array<int>; "
    "  public constructor(e: Array<int>) "
    "    _e := e; "
    "  end constructor; "
    "  public method Get(): int "
    "    return _e.Count; "
    "  end Get; "
    "end E; "
    "public class O "
    "  private _o: Array<int>; "
    "  public constructor(o: owned Array<int>) "
    "    _o := o; "
    "  end constructor; "
    "  public method Get(): int "
    "    return _o.Count; "
    "  end Get; "
    "end O; "
    // fix-forward (the rev-m96 over-rejection): an OVERLOADED constructor set
    // where one candidate takes a collection formal PLUS a defaulted
    // parameter (`(xs: Array<int>, k: int := 10)`) and the other takes a
    // string (`(name: string)`), called as `new LibArg.V([5, 6])`.
    //
    // `V` declares the COLLECTION candidate first and `W` declares the
    // STRING one first — the reviewer's g04 / g05 probes, one per declaration
    // order, because the §22.6 ranking is order-sensitive.
    "public class V "
    "  public Sum: int := 0; "
    "  public constructor(xs: Array<int>, k: int := 10) "
    "    Sum := xs.Count + k; "
    "  end constructor; "
    "  public constructor(name: string) "
    "    Sum := name.Length; "
    "  end constructor; "
    "end V; "
    "public class W "
    "  public Sum: int := 0; "
    "  public constructor(name: string) "
    "    Sum := name.Length; "
    "  end constructor; "
    "  public constructor(xs: Array<int>, k: int := 10) "
    "    Sum := xs.Count + k; "
    "  end constructor; "
    "end W; ";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
//
// This is the §28.3 half of the fix: the literal is a FRESH owned production
// on the CALLER's side of the call. A plain (borrowing) formal leaves the
// caller owning it, so the scope-end disposal must discharge it; an `owned`
// formal takes ownership (§22.3 / §28.8) and the CALLEE discharges it, so
// there is no caller-side disposal. A leak here is a collection nobody
// disposed; a double free is one disposed twice.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

JitResult runApp(const std::string& appBody) {
    std::string app =
        "module AppArg; "
        "import System; "
        "import LibArg; "
        "public class Program "
        "  public static method Main(): int " + appBody +
        "    return 0; "
        "  end Main; "
        "end Program; ";
    return runAotModules({ModuleSource{"LibArg", kLib},
                          ModuleSource{"AppArg", app}},
                         "AppArg");
}

} // namespace

// ROW 1 — the issue's own repro: a COLLECTION LITERAL as an EXPLICIT argument
// to an IMPORTED constructor. The construction must lower, the constructor
// body must run, and the instance must hold the literal.
//
// BEFORE the fix: the call was abandoned and the program printed `0` (with
// the #2658 residual warning). AFTER: `2`.
BEZEL_TEST(xmod_imported_ctor_literal_argument_10573,
           imported_constructor_takes_a_collection_literal_argument) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibArg.C([9, 9]).Get()).ToString()); ");
    expectClean(r, 0, std::string("2\n"));
}

// ROW 2 — the literal's VALUE, not just its count: the first element of the
// imported literal is `9`. The field the constructor assigns is only
// non-default if the constructor BODY RAN.
//
// BEFORE the fix: the program printed `0`. AFTER: `9`.
BEZEL_TEST(xmod_imported_ctor_literal_argument_10573,
           imported_constructor_body_runs_with_the_literal) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibArg.C([9, 9]).First()).ToString()); ");
    expectClean(r, 0, std::string("9\n"));
}

// ROW 3 — the other literal FORMS and the other TARGET shapes travel the
// same way: a DICTIONARY default (A.7's `:` form), an INLINE-ARRAY target
// (§15.1's `[3]int`, a VALUE type built IN PLACE — the heap materializer
// declines it), and an EMPTY literal.
//
// BEFORE the fix: every one of these constructions was abandoned. AFTER: `1`
// (the dictionary's entry count), `3` (the inline array's third element), `0`
// (the empty literal's count).
BEZEL_TEST(xmod_imported_ctor_literal_argument_10573,
           imported_constructor_takes_dictionary_inline_and_empty_literals) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibArg.D([\"a\": 1]).Get()).ToString()); "
        "    Console.WriteLine((new LibArg.I([1, 2, 3]).Get()).ToString()); "
        "    Console.WriteLine((new LibArg.E([]).Get()).ToString()); ");
    expectClean(r, 0, std::string("1\n3\n0\n"));
}

// ROW 4 — the §28.3 ownership half, the BORROWING formal: 200 constructions,
// each materializing its own collection. The caller owns the fresh
// collection and must discharge it at scope end — a leak is a collection
// nobody disposed, a double free is one disposed twice. (A one-shot leak
// repro hides under the sanitizer's noise, so the loop is 200×.)
//
// BEFORE the fix: nothing was materialized at all. AFTER: `400` (200 × 2).
BEZEL_TEST(xmod_imported_ctor_literal_argument_10573,
           imported_constructor_literal_argument_is_leak_free_per_construction) {
    JitResult r = runApp(
        "    var n := 0; "
        "    for var i in 0..<200 do "
        "      n := n + (new LibArg.C([9, 9]).Get()); "
        "    end for; "
        "    Console.WriteLine(n.ToString()); ");
    expectClean(r, 0, std::string("400\n"));
}

// ROW 5 — the §28.3 ownership half, the `owned` formal: the callee takes
// ownership (§22.3 / §28.8) and discharges it, so the CALLER must not
// discharge it too — a caller-side disposal here would be a double free.
//
// BEFORE the fix: nothing was materialized at all. AFTER: `400` (200 × 2).
BEZEL_TEST(xmod_imported_ctor_literal_argument_10573,
           imported_constructor_owned_literal_argument_is_discharged_by_the_callee) {
    JitResult r = runApp(
        "    var n := 0; "
        "    for var i in 0..<200 do "
        "      n := n + (new LibArg.O([1, 2]).Get()); "
        "    end for; "
        "    Console.WriteLine(n.ToString()); ");
    expectClean(r, 0, std::string("400\n"));
}

// ROW 6 — fix-forward (the rev-m96 OVER-REJECTION): an IMPORTED class with an
// OVERLOADED constructor set, one candidate taking a collection formal plus a
// defaulted parameter and the other a string, called with a collection literal.
//
// THE DEFECT THIS ROW PINS. The §22.6 ranking cannot choose between the
// candidates when the argument is a collection literal — a literal has no
// standalone type (§15.4), so every candidate's slot "matches" it — and the
// exact-arity candidate is picked. The chosen candidate's parameter is a
// STRING, so the literal cannot be materialized against it, and the #10573
// commit turned that into a HARD REJECT:
//
//   "a collection literal `[...]` cannot target the imported constructor's
//    parameter type here — §15.4 admits only a concrete collection target"
//
// MEASURED (rev-m96): the program was REFUSED on that tip, where the BASE
// compiled it (with the #2658 "constructor body will not run" warning) and
// answered 0. A rejection replacing a degraded value is a regression of a
// program that BUILT, and the message was misleading — the literal is
// perfectly targetable; it is the OVERLOAD RESOLUTION that could not pick the
// candidate whose parameter admits it.
//
// AFTER the fix-forward the call is ABANDONED (as the base abandoned it) and
// the §17.13 residual-loudness #2658 warning fires — the honest report of a
// residual the compiler cannot lower. The `0` this row pins is that DEGRADED
// value, NOT a value the compiler is happy about: the underlying ambiguity
// (an overloaded imported constructor set whose collection-taking candidate
// is not the exact-arity one) is a separate defect, filed on its own.
//
// The row's FIRST claim is the one that matters: the program COMPILES. Before
// the fix-forward it did not — it was a compile error — so the row is RED
// without the fix-forward.
//
// `V` and `W` are the reviewer's g04 / g05 probes: the SAME class with the
// two candidates declared in the two orders.
BEZEL_TEST(xmod_imported_ctor_literal_argument_10573,
           imported_overloaded_constructor_set_keeps_the_base_behaviour) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibArg.V([5, 6])).Sum.ToString()); "
        "    Console.WriteLine((new LibArg.W([5, 6])).Sum.ToString()); ");
    // The program compiled and ran: the call is no longer REFUSED. (The
    // harness packs a compile REJECT into `ran == false` plus one Error
    // diagnostic, so `ran` IS the refusal oracle here.)
    didNotCrash(r, 0, std::string("0\n0\n"));
    // No diagnostic is an Error: the misleading "cannot target" reject is
    // gone. (The residual itself is reported by the COMPILER as the §17.13
    // #2658 warning — "no constructor call could be lowered for this
    // imported type" — which the harness does not carry in `diagnostics`;
    // the row's claim is the compile itself, and the warning is quoted in
    // the comment above and in the lane's handback.)
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

} // namespace bezel::module
