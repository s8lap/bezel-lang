// fix #10258 (stdlib §5 / §4.1 / §1 "Conditional members", v0.361): the §5
// ELEMENT-ACCESS tier over a built-in INTERFACE head (`IList<Fn>`) read a
// FUNCTION element whose CALL did not lower — the store was dropped and the
// program answered 0 where the element's value was expected.
//
// THE DEFECT. The ELEMENT read is NOT the defect: over an `IList<Fn>` the
// compiler emits the same `bz_array_get` read the concrete `Array<Fn>` head
// emits (an `IList<T>` IS the array-backed `Array<T>` that implements it —
// stdlib §4.1 declares the interface, stdlib §4.4 the class, and the runtime
// value of the interface-typed receiver is the same `bz_array_t*`). What was
// missing is the STATIC TYPE of the read-out.
//
// The `*OrNull` tier (stdlib §5: `FirstOrNull`, `LastOrNull`,
// `SingleOrNull`, `ElementAtOrNull` — a conditionally admitted tier, see
// stdlib §1's "Conditional members" row) was absent from
// the table of the §5 operators sema TYPES over a borrowing list interface, so
// the call was left UNTYPED there. An untype read-out carries no function
// type, so the call of the read-out value had no lowering arm at all: the
// assignment's right-hand side produced no value, the store was dropped
// (the #2961 warning) and the program kept the previous value — a SILENT
// wrong answer.
//
// MEASURED on the base (r30-c1 @ 76e9e067a), the issue's own repro verbatim:
//
//   p19_ilist_param_bind.bzl:8:28: warning: internal: assignment RHS
//   expression failed to lower to a value for this assignment's target (store
//   dropped — target retains its previous value) — #2961
//   0                       (expected 19900 — the sum of 0 .. 199)
//
// The same missing type also cost the read-out its OWNED-ALIAS
// classification (issue #9998: a read-out copy of a runtime-managed value
// takes a reference of its own — §28.9 / §9.7 / §28.11), so the local named
// the SLOT's reference instead of one of its own.
//
// THE FIX. The `*OrNull` tier is in the table of the operators codegen
// lowers on that head (codegen's array-receiver arm folds the borrowing list
// interface in), so sema types it at the ELEMENT type — the same `T?` the
// concrete `Array<T>` forms — and everything downstream (the callee-kind
// gate, the fnval null check, the owned alias) reads that type.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit (the lane
// contract's rule for disposal / ownership work). Every row asserts the
// program's own stdout and exit code as well as the leak count, so the
// silent zero-answer cannot pass, and the program LOOPS 200 times (the
// issue's own repro) so neither a use-after-free nor a leak can hide under
// the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Every row below is RED on the base and GREEN
// with the fix.
//
// NOT PINNED HERE (base-green controls — the concrete `Array<Fn>` twin and the
// value-element tier): they are green on the base, so a gtest row would pin
// nothing. They are left in the lane's probe directory under
// `corpus-candidates/` for the harvest lane.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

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
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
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

// THE ISSUE'S OWN REPRO, verbatim (issue #10258): a FUNCTION element read out
// of an `IList<Fn>` by the §5 element-access terminal `FirstOrNull()`, and the
// read-out CALLED.
//
// The lambda captures the loop variable `i`, so each iteration's closure is
// its own cell and the sum is 0 + 1 + ... + 199 = 19900.
//
// RED on the base: the store is dropped (#2961) and the program answers 0.
// GREEN with the fix: 19900.
BEZEL_TEST(ilist_fn_element_call_10258,
           ilist_fn_first_or_null_element_is_callable_spec_5) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  static method Use(a: IList<Fn>): int "
        "    var q := a.FirstOrNull(); "
        "    var n := 0; "
        "    if q <> null then n := q!(); end if; "
        "    return n; "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); "
        "      a.Add(lambda() => i); "
        "      t := t + Program.Use(a); "
        "      a.Clear(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// THE OTHER BORROWING LIST INTERFACE HEAD: `IReadOnlyList<T>` (stdlib §4.1) is
// the SAME runtime slot as `IList<T>` — the array-backed `Array<T>` — so the
// tier reads the element the same way and must type it the same way.
//
// RED on the base: the store is dropped (#2961) and the program answers 0.
// GREEN with the fix: 19900.
BEZEL_TEST(ilist_fn_element_call_10258,
           ireadonlylist_fn_first_or_null_element_is_callable_spec_4_1) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  static method Use(a: IReadOnlyList<Fn>): int "
        "    var q := a.FirstOrNull(); "
        "    var n := 0; "
        "    if q <> null then n := q!(); end if; "
        "    return n; "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); "
        "      a.Add(lambda() => i); "
        "      t := t + Program.Use(a); "
        "      a.Clear(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// THE OWNERSHIP SHAPE (issue #9998's shape over an interface head — the
// issue's p07): the read-out is bound to a local and the collection gives
// its slot reference back (`Clear()`) while that local is still live. §28.9 /
// §9.7 / §28.11: the read-out copy is runtime-managed, so it takes a
// reference of its OWN — the local must not name the slot's reference.
//
// RED on the base: the store is dropped (#2961) and the program answers 0.
// GREEN with the fix: 19900, and the sanitizer leg confirms the read-out
// holds the closure alive across the `Clear()`.
BEZEL_TEST(ilist_fn_element_call_10258,
           ilist_fn_first_or_null_read_out_survives_clear_spec_28_9) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); "
        "      a.Add(lambda() => i); "
        "      var il: IList<Fn> := a; "
        "      var q := il.FirstOrNull(); "
        "      a.Clear(); "
        "      if q <> null then t := t + q!(); end if; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// THE FOURTH MEMBER OF THE TIER: `ElementAtOrNull(index: int): T?` (stdlib
// §5 — the index form of the same read-out copy).
//
// RED on the base: the call is REFUSED (codegen's #8229 guard refuses an
// `ElementAtOrNull` whose result was not typed `T?`), so the program never
// runs. GREEN with the fix: the element is read and called.
BEZEL_TEST(ilist_fn_element_call_10258,
           ilist_fn_element_at_or_null_element_is_callable_spec_5) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  static method Use(a: IList<Fn>): int "
        "    var q := a.ElementAtOrNull(0); "
        "    var n := 0; "
        "    if q <> null then n := q!(); end if; "
        "    return n; "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); "
        "      a.Add(lambda() => i); "
        "      t := t + Program.Use(a); "
        "      a.Clear(); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

}  // namespace
