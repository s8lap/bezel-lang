// Codegen/iteration — a closure LOCAL handed to a LAZY LINQ operator
// (`Select` / `Where` / `Zip` / `GroupBy`) is released exactly once (issue
// #10158, §28.9 / §28.14 *Call-bounded × deferred activation* / stdlib §5
// *Callback retention*, v0.361).
//
// THE SHAPE. A function-value LOCAL that is passed to a lazy §5 operator:
//
//   var f: (string) -> string? := lambda(s) => s + "?";
//   for var w in ws.Select(f) do ... end for;
//
// THE DEFECT (MEASURED on the base, r30-c1 @ ee9612b91, with
// `bezelc --sanitize=address` and `ASAN_OPTIONS=detect_leaks=1`, 200 passes —
// the issue's own repros):
//
//   Select with a closure LOCAL   -> 12800 B / 200 allocations (64 B each)
//   Where  with a closure LOCAL   -> 12800 B / 200 allocations (64 B each)
//   Zip    with a closure LOCAL   -> 12800 B / 200 allocations (64 B each)
//   GroupBy with a closure LOCAL  -> 12800 B / 200 allocations (64 B each)
//
// One 64 B `%bz.closure` cell per call, `calloc`'d in the caller's own frame.
// The INLINE-LAMBDA control (the same program with the lambda written at the
// call) is CLEAN on the base — the inline producer's +1 is transferred into
// the lazy node and given back at the node's dispose.
//
// THE ROOT CAUSE (two halves, both missing).
//
// stdlib §5 (*Callback retention*): "A predicate/selector/key/combiner passed
// to a **lazy** operator that takes one … is **retained by the returned query
// value until enumeration**, not just for the duration of the call." That is
// the normative instance of §28.14's *Call-bounded × deferred activation*
// frame-residence rule (a lazy query operator's query value is a
// deferred-activation frame): the query value holds a REFERENCE OF ITS OWN on
// the callback.
//
//   1. The lazy node took NO reference on a BORROWED callback: the node's
//      `own_closure` stayed 0 ("release the operator's closure only when it
//      was an inline lambda literal we own"), so nothing ever gave the cell
//      back.
//   2. The closure escape walk classified the callback argument position as
//      a plain ESCAPE, so the LOCAL's own scope-end `bz_closure_release` was
//      never armed either.
//
// ⇒ The cell's one reference had no owner: it leaked, once per call.
//
// THE FIX.
//
//   1. `src/codegen/LlvmBackend_Calls3.cpp` — the lazy node takes a reference
//      of its OWN on a borrowed callback (`bz_closure_retain` at the operator
//      site + `bz_lazy_own_closure`, so the node gives that reference back at
//      its dispose). An INLINE producer is unchanged: its +1 is transferred
//      into the node. `GroupBy` is the one operator whose node is built by a
//      DIFFERENT path (`lowerGroupByMaterialize`); there the DEFERRED node
//      takes the reference of its own and the EAGER materialization (which
//      runs inside the call) takes none.
//   2. `src/codegen/LlvmBackend_Setup.cpp` — the escape walk's new
//      `ClosureSlotPolicy` fact makes the callback argument position a
//      REFERENCE-TAKING site, so the local keeps its own reference and gives
//      it back at its scope end (through the existing
//      `closureEscapingScopeEndRelease_` path — the query value may outlive
//      the scope, so the closure's capture cells stay with its env
//      destructor).
//
// The two halves are driven by ONE predicate (`Emitter::isLazyLinqCallbackArg`),
// so the node's retain and the walker's relief cannot drift apart.
//
// ORACLE. `runAotChecked` — the checked AOT path with AddressSanitizer over
// the GENERATED code and LeakSanitizer at exit. Every row asserts the
// program's own output AND its exit code AND that LeakSanitizer counted
// nothing, so a silent zero-fill cannot pass. The rows LOOP (200 iterations
// inside the program), so the per-call leak cannot hide under the sanitizer's
// noise floor.
//
// per §28.9, §28.14, stdlib §5 (issue #10158)

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// The issue's repro: a `Select` whose callback is held in a LOCAL. `ws` holds
// four elements; for k = 200 ("a200", "bb200", "a200", "ccc") the callback
// returns "a200?" (5), "bb200?" (6), "a200?" (5) and "ccc?" (4) — all
// non-null, so the counter is 5 + 6 + 5 + 4 = 20.
//
// The program runs `Once` 200 times (the issue's own 200-pass loop), so a
// per-call leak of one closure cell multiplies to 200.
std::string localSelectProg() {
    return "module M; import System.Collections.Linq; "
           "public class P "
           "  public static method Once(k: int): int "
           "    using var ws: Array<string> := [\"a\" + k.ToString(), \"bb\" + k.ToString(), "
           "\"a\" + k.ToString(), \"ccc\"]; "
           "    var t: int := 0; "
           "    var f: (string) -> string? := lambda(s) => s + \"?\"; "
           "    for var w in ws.Select(f) do "
           "      if w <> null then t := t + w.Length; end if; "
           "    end for; "
           "    return t; "
           "  end Once; "
           "  public static method Main(): int "
           "    var r: int := 0; "
           "    for var k in 1 .. 200 do r := Once(k); end for; "
           "    Console.WriteLine(r.ToString()); "
           "    return 0; "
           "  end Main; "
           "end P;";
}

// The `Where` twin of the row above: the callback is a PREDICATE held in a
// local. `s.Length > 2` holds for "a200" (4), "bb200" (5), "a200" (4) and
// "ccc" (3) — all four pass, so the counter is 4 + 5 + 4 + 3 = 16.
std::string localWhereProg() {
    return "module M; import System.Collections.Linq; "
           "public class P "
           "  public static method Once(k: int): int "
           "    using var ws: Array<string> := [\"a\" + k.ToString(), \"bb\" + k.ToString(), "
           "\"a\" + k.ToString(), \"ccc\"]; "
           "    var t: int := 0; "
           "    var f: (string) -> bool := lambda(s) => s.Length > 2; "
           "    for var w in ws.Where(f) do t := t + w.Length; end for; "
           "    return t; "
           "  end Once; "
           "  public static method Main(): int "
           "    var r: int := 0; "
           "    for var k in 1 .. 200 do r := Once(k); end for; "
           "    Console.WriteLine(r.ToString()); "
           "    return 0; "
           "  end Main; "
           "end P;";
}

// The `Zip` twin: the COMBINER is the SECOND argument of `Zip` (the other
// source), so it exercises the callback position the `Select` / `Where` rows
// do not. `ws` holds "a200" (4) and "bb200" (5); `xs` holds 1 and 2. The
// combiner returns "a2001" (5) and "bb2002" (6) — the counter is 5 + 6 = 11.
std::string localZipProg() {
    return "module M; import System.Collections.Linq; "
           "public class P "
           "  public static method Once(k: int): int "
           "    using var ws: Array<string> := [\"a\" + k.ToString(), \"bb\" + k.ToString()]; "
           "    using var xs: Array<int> := [1, 2]; "
           "    var t: int := 0; "
           "    var f: (string, int) -> string? := lambda(s, i) => s + i.ToString(); "
           "    for var w in ws.Zip(xs, f) do "
           "      if w <> null then t := t + w.Length; end if; "
           "    end for; "
           "    return t; "
           "  end Once; "
           "  public static method Main(): int "
           "    var r: int := 0; "
           "    for var k in 1 .. 200 do r := Once(k); end for; "
           "    Console.WriteLine(r.ToString()); "
           "    return 0; "
           "  end Main; "
           "end P;";
}

// The `GroupBy` twin: the KEY SELECTOR is held in a local. `GroupBy` is the
// one §5 operator whose node is built by a DIFFERENT path
// (`lowerGroupByMaterialize`, which threads the closure through
// `bz_lazy_groupby`'s own `own_closure` argument), so the fix drives its two
// halves at two places — the escape walk's shared predicate (the callback
// position is a reference-taking site) and the lowering's own path (the
// DEFERRED node takes a reference of its own; the EAGER materialization runs
// inside the call and needs none). `ws` holds "a200" (4), "bb200" (5),
// "a200" (4) and "ccc" (3) — the counter is 4 + 5 + 4 + 3 = 16.
std::string localGroupByProg() {
    return "module M; import System.Collections.Linq; "
           "public class P "
           "  public static method Once(k: int): int "
           "    using var ws: Array<string> := [\"a\" + k.ToString(), \"bb\" + k.ToString(), "
           "\"a\" + k.ToString(), \"ccc\"]; "
           "    var t: int := 0; "
           "    var f: (string) -> string := lambda(s) => s.Substring(0, 1); "
           "    for var g in ws.GroupBy(f) do "
           "      for var w in g do t := t + w.Length; end for; "
           "    end for; "
           "    return t; "
           "  end Once; "
           "  public static method Main(): int "
           "    var r: int := 0; "
           "    for var k in 1 .. 200 do r := Once(k); end for; "
           "    Console.WriteLine(r.ToString()); "
           "    return 0; "
           "  end Main; "
           "end P;";
}

// The DEFERRED `GroupBy` twin: the query VALUE is BOUND to a local
// (`var g := ws.GroupBy(f);`) and enumerated afterwards, so the node outlives
// the call and keeps the key closure until its first `MoveNext` — the node
// must hold a reference OF ITS OWN on the borrowed callback. Same counter:
// 4 + 5 + 4 + 3 = 16.
std::string localGroupByDeferredProg() {
    return "module M; import System.Collections.Linq; "
           "public class P "
           "  public static method Once(k: int): int "
           "    using var ws: Array<string> := [\"a\" + k.ToString(), \"bb\" + k.ToString(), "
           "\"a\" + k.ToString(), \"ccc\"]; "
           "    var t: int := 0; "
           "    var f: (string) -> string := lambda(s) => s.Substring(0, 1); "
           "    var g := ws.GroupBy(f); "
           "    for var grp in g do "
           "      for var w in grp do t := t + w.Length; end for; "
           "    end for; "
           "    return t; "
           "  end Once; "
           "  public static method Main(): int "
           "    var r: int := 0; "
           "    for var k in 1 .. 200 do r := Once(k); end for; "
           "    Console.WriteLine(r.ToString()); "
           "    return 0; "
           "  end Main; "
           "end P;";
}

}  // namespace

// Row 1 — the ISSUE'S OWN REPRO: a `Select` whose callback is a closure
// LOCAL. RED on the base (12800 B / 200 allocations over the 200 passes).
BEZEL_TEST(lazy_linq_closure_local_release_10158,
           select_closure_local_released_spec_28_9) {
    expectClean(runAotChecked(localSelectProg()), 0, "20\n");
}

// Row 2 — the `Where` twin of row 1 (the predicate held in a local). RED on
// the base (12800 B / 200 allocations).
BEZEL_TEST(lazy_linq_closure_local_release_10158,
           where_closure_local_released_spec_28_9) {
    expectClean(runAotChecked(localWhereProg()), 0, "16\n");
}

// Row 3 — the `Zip` twin: the COMBINER is the second argument. RED on the
// base (12800 B / 200 allocations).
BEZEL_TEST(lazy_linq_closure_local_release_10158,
           zip_closure_local_released_spec_28_9) {
    expectClean(runAotChecked(localZipProg()), 0, "11\n");
}

// Row 4 — the `GroupBy` twin: the KEY SELECTOR is held in a local and the
// materialization runs inside the call (the EAGER path). RED on the base
// (12800 B / 200 allocations).
BEZEL_TEST(lazy_linq_closure_local_release_10158,
           groupby_closure_local_released_spec_28_9) {
    expectClean(runAotChecked(localGroupByProg()), 0, "16\n");
}

// Row 5 — the DEFERRED `GroupBy` twin: the query value is BOUND to a local
// and enumerated afterwards, so the node outlives the call and keeps the key
// closure — the node must hold a reference of its own. RED on the base
// (12800 B / 200 allocations).
BEZEL_TEST(lazy_linq_closure_local_release_10158,
           groupby_deferred_closure_local_released_spec_28_9) {
    expectClean(runAotChecked(localGroupByDeferredProg()), 0, "16\n");
}
