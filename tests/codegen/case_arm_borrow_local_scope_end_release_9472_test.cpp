// Regression tests for issue #9472 — a `case` expression whose ARM READS a
// function-typed local leaked that local's closure: the `case` path never
// discharged the reference it borrowed from the local, and the local's own
// scope-end release was suppressed, so the closure object was never
// reclaimed. 64 B per scope; the program's OUTPUT is correct.
//
// THE DEFECT.
//
// §28.9 (v0.360) puts a function value's backing object under the runtime's
// lifetime, verbatim:
//
//   "Runtime management governs the *function value itself* — the
//    heap-allocated closure object that backs it — and relaxes nothing about
//    the values the closure captures"
//
// so the 64 B cell a lambda literal forms is a +1 the OWNER must discharge
// exactly once. The owner of `var f: (int) -> int := lambda(x: int) => x +
// 100;` is `f`.
//
// §19.2 (v0.360) makes the `case` spelling follow the same ownership rule
// as the `if` spelling: "the ownership of the `case` result follows the
// arm-meet rule of §28.3's producers table — identical to `??` and the `if`
// expression". §28.3's producers row for an expression-position `case` is
// the MEET of the arms' ownership states, and a `null` arm ABSORBS (K7.5:
// "a `null`-literal or bottom-typed (`throw`) arm absorbs to the other
// arm's state"). So `case k of 0 => f, _ => null` over an OWNING `f` is a
// BORROW join: the sources keep their own references and release them at
// their own scope ends, and the join's consumer takes a reference of its
// own.
//
// TWO PLACES SAID OTHERWISE.
//
// 1. THE ESCAPE WALK. `ClosureEscapeWalker` (src/codegen/LlvmBackend_Setup.cpp)
//    walks a LocalDecl's initializer with `safeRead=false` (the bind may hand
//    the value on) and the ConditionalExpr arm INHERITED that into each
//    branch — "each branch forwards the value on to the parent position, so
//    inherit `safeRead`". The CaseExpr arm walked every arm body with
//    `safeRead=false` instead, so an arm's read of `f` read as a plain
//    ESCAPE of `f`. An escaping local gets NO scope-end release, so `f`'s
//    own cell was never given back.
//
// 2. THE BORROWED-READ PREDICATE. `isBorrowedClosureRead` recognized the
//    `if` expression over borrowed arms (so the bound local took a
//    reference of its own at the bind) but NOT the `case` expression over
//    the same arms, so the bound local took NO reference of its own and
//    the join was a borrow of a source whose release was suppressed — the
//    cell leaked.
//
// MEASURED on the base (`r30-c1` @ `970e339c0`) with `bezelc --sanitize=address`,
// the issue's own repro: "SUMMARY: AddressSanitizer: 64 byte(s) leaked in 1
// allocation(s)" (the single-iteration form is reported in 3-7 of 10 runs —
// the leaked block stays REACHABLE through a stale pointer on the runs
// LeakSanitizer does not report it, which is why the rows here LOOP 200x:
// 200 unreachable cells are reported every time).
//
// THE FIX. The walker reads a `case` arm body the way it reads an `if`
// branch — in the position the whole `case` expression occupies, so the
// parent's `safeRead` is inherited — and `isBorrowedClosureRead` recognizes
// the `case` join over borrowed arms (a `null` / `throw` arm absorbs, K7.5),
// so the bound local takes its own reference at the bind and the source
// keeps its own. The closure cell is then released exactly once: by the
// source's scope-end release, and the bound local's own reference by its
// own.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own output AND that LeakSanitizer counted nothing, so a
// silent zero-fill cannot pass and no double free can hide. `runAot` CANNOT be
// the oracle here: it does not run the AddressSanitizer pass over the
// generated module (only `runAotChecked` sets `opts.sanitizeAddress`), so the
// leak would go unreported and every row would be green on the base — pinning
// nothing. This is the same reason the neighbouring #9257 / #9458 rows
// (tests/codegen/conditional_mixed_arm_closure_release_9257_test.cpp,
// tests/codegen/conditional_mixed_arm_borrow_local_scope_end_release_9458_test.cpp)
// use the checked oracle, and lane-contract §5 requires it for
// disposal/ownership work. The rows LOOP (200 iterations inside the
// program), so the leak cannot hide under the sanitizer's noise.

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
// and neither AddressSanitizer nor LeakSanitizer fired. `runAotChecked`
// reports an abort and any sanitizer report as `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

}  // namespace

// ROW 1 — the issue's LITERAL repro: a function-typed local `f` (an OWNING
// producer of its own 64 B cell) is READ in a `case` arm; the other arm is
// `null` (which absorbs, K7.5). The join is a BORROW of `f`, so `f` keeps
// its own reference and must release it at its own scope end. `f(1) = 101`,
// so the total is 200 x 101 = 20200.
//
// RED on the base: 12800 B leaked in 200 allocations (the issue's own
// single-iteration form reports 64 B in 1 allocation). GREEN with the fix.
BEZEL_TEST(case_arm_borrow_local_scope_end_release_9472,
           issue_repro_case_arm_reads_a_function_typed_local) {
    const std::string src =
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    var k := 0; "
        "    for var i in 0 ..< 200 do "
        "      var f: (int) -> int := lambda(x: int): int => x + 100; "
        "      var a := (case k of 0 => f, _ => null); "
        "      if a <> null then t := t + a(1); end if; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "20200\n");
}

// ROW 2 — the MULTI-ARM shape: two function-typed locals are read in two
// arms, the third arm is `null`. Both sources keep their own references and
// release them at their own scope ends; the bound local takes a reference of
// its own at the bind. `k` is 0, so the `f` arm is the one taken and
// `f(1) = 101` — the total is 200 x 101 = 20200.
//
// RED on the base: 25600 B leaked in 400 allocations (two cells per
// iteration — `g`'s cell leaks too, its arm never being taken does not
// matter: the escape verdict is per scope, not per path). GREEN with the fix.
BEZEL_TEST(case_arm_borrow_local_scope_end_release_9472,
           multi_arm_case_reads_two_function_typed_locals) {
    const std::string src =
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    var k := 0; "
        "    for var i in 0 ..< 200 do "
        "      var f: (int) -> int := lambda(x: int): int => x + 100; "
        "      var g: (int) -> int := lambda(x: int): int => x + 200; "
        "      var a := (case k of 0 => f, 1 => g, _ => null); "
        "      if a <> null then t := t + a(1); end if; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "20200\n");
}

// ROW 3 — the GUARD-ARM shape: the arm that reads the local is guarded
// (`0 when c => f`). The guard is a separate expression; the arm's RESULT
// is still the join's value, so the arm's read of `f` is still the
// value-forwarding read the `if` branch's is. `f(1) = 101`, so the total is
// 200 x 101 = 20200.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
BEZEL_TEST(case_arm_borrow_local_scope_end_release_9472,
           guarded_case_arm_reads_a_function_typed_local) {
    const std::string src =
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    var k := 0; "
        "    var c := true; "
        "    for var i in 0 ..< 200 do "
        "      var f: (int) -> int := lambda(x: int): int => x + 100; "
        "      var a := (case k of 0 when c => f, _ => null); "
        "      if a <> null then t := t + a(1); end if; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "20200\n");
}

// ROW 4 — the BOTH-BORROW shape: every arm reads the same function-typed
// local, so the join's type is the NON-NULLABLE function type and the bound
// local takes its own reference at the bind (the `if` join over the same
// arms has always done this — `isBorrowedClosureRead`'s ConditionalExpr
// arm). `f(1) = 101`, so the total is 200 x 101 = 20200.
//
// RED on the base: 12800 B leaked in 200 allocations (20/20 runs report it
// on the base — the both-borrow shape is the most deterministic of the
// family). GREEN with the fix.
BEZEL_TEST(case_arm_borrow_local_scope_end_release_9472,
           every_arm_reads_the_same_function_typed_local) {
    const std::string src =
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    var k := 0; "
        "    for var i in 0 ..< 200 do "
        "      var f: (int) -> int := lambda(x: int): int => x + 100; "
        "      var a := (case k of 0 => f, _ => f); "
        "      t := t + a(1); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "20200\n");
}
