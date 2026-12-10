// fix #10553 (stdlib §4.4 clause (3) / spec §31.1, v0.361): a Sort/Sorted
// comparer that THROWS mid-sort leaked the EXCEPTION's own allocations —
// 3 x 64 B per sort, 600 allocations / 38 400 B over the issue's 200-iteration
// loop.
//
// THE DEFECT. §31.1 gives a raised exception's instance to the runtime's
// exception machinery, and that machinery holds exactly ONE in-flight instance
// (the thread's `bz_exc` slot). The builtin sort's callback loop kept
// INVOKING the comparer after it had raised: `bz_array_sort_closure` runs
// `std::sort`, which calls the comparer four times for a three-element array,
// and every call re-entered the comparer's body, which minted a FRESH 64-byte
// exception instance and OVERWROTE the in-flight slot. The first three
// instances were therefore orphaned — nothing pointed at them any more and
// their owner (the exception machinery) had lost them — and LEAKED. Only the
// LAST instance was still in flight when the sort returned, so only it was
// disposed by the matching catch arm.
//
// The array's own storage and the closure cell were released on the throw
// edge; only the exception's allocations survived. The program itself was
// correct: it printed "caught" 200 times and exited 0.
//
// MEASURED on the base (r30-c1 @ 6eecebb0c), the first row's program:
// "SUMMARY: AddressSanitizer: 38400 byte(s) leaked in 600 allocation(s)",
// every leaked block allocated in the comparer's own frame (`lam$0`).
//
// THE FIX. The sort stops at the FIRST raise: `bz_array_sort_closure` records
// the in-flight slot's value when the sort starts and does not invoke the
// comparer again once the slot holds a DIFFERENT, non-null instance. One
// instance is minted, it is the one that propagates (stdlib §4.4 clause (3):
// "a comparer that throws mid-sort propagates the exception"), and the
// matching catch arm disposes it.
//
// The test is "the comparer has raised SINCE THE SORT STARTED", not "an
// exception is in flight": a sort that runs while an exception is already in
// flight (a `finally` entered on an exception edge) must still sort, and a
// comparer that raises and catches internally leaves the slot empty again.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own stdout and exit code as well as the leak count, so a
// silent zero-fill cannot pass, and each program LOOPS 200 times (the issue's
// own amplification) so a 64 B/call leak cannot hide under the sanitizer's
// noise.
//
// FAIL-WITHOUT / PASS-WITH. Every row below is RED on the base (the leak
// count, and the comparer's call count) and GREEN with the fix.
//
// The rows that pin the ADMISSION and the propagation of a throwing comparer
// (and the closure-cell release) live beside this one, in
// tests/codegen/sort_comparer_formal_8434_test.cpp.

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
// fired.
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

// 200 caught exceptions — the program's own value, asserted exactly so a
// silent zero-fill cannot pass.
std::string caughtLines() {
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "caught\n";
    return expected;
}

}  // namespace

// ---------------------------------------------------------------------------
// THE ISSUE'S OWN REPRO, verbatim (issue #10553's `## The defect` block).
//
// RED on the base (r30-c1 @ 6eecebb0c): "SUMMARY: AddressSanitizer: 38400
// byte(s) leaked in 600 allocation(s)" — three orphaned exception instances
// per sort. GREEN with the fix.
// ---------------------------------------------------------------------------
BEZEL_TEST(array_sort_throw_leak_10553,
           issue_repro_throwing_comparer_leaks_nothing) {
    const JitResult r = runAotChecked(R"(module M;
public class Program
  public static method Main(): int
    for var i in 0..<200 do
      var a: Array<int> := [3, 1, 2];
      try
        a.Sort(lambda(x, y) => throw new InvalidOperationException("boom"));
      catch
        InvalidOperationException => Console.WriteLine("caught"),
      end try;
    end for;
    return 0;
  end Main;
end Program;
)");
    expectClean(r, 0, caughtLines());
}

// ---------------------------------------------------------------------------
// THE COMPARER RUNS ONCE. stdlib §4.4 clause (3): "a comparer that throws
// mid-sort propagates the exception" — THE exception, the one the comparer
// raised. The sort's callback loop used to keep invoking the comparer after
// it had raised (four times for a three-element array), so the LAST raise's
// instance was the one that propagated and the earlier ones were orphaned.
//
// The comparer counts its own invocations in a captured cell, so the program
// prints how many times it ran: exactly ONCE with the fix (the first raise
// stops the sort). The count is read AFTER the sort, so it is the count of
// invocations the sort actually made.
//
// RED on the base: the count is the number of comparisons the runtime's sort
// made (four for a three-element array) — never one — and the three orphaned
// instances leak. GREEN with the fix: the count is 1 and nothing leaks.
//
// The count is not the number of comparisons a particular standard library
// happens to make: the row asserts the ONE the fix guarantees, so it does not
// depend on the sort's internal comparison count.
// ---------------------------------------------------------------------------
BEZEL_TEST(array_sort_throw_leak_10553,
           throwing_comparer_runs_once_and_leaks_nothing) {
    const JitResult r = runAotChecked(R"(module M;
public class Program
  public static method Main(): int
    for var i in 0..<200 do
      var calls := 0;
      var a: Array<int> := [3, 1, 2];
      try
        a.Sort(lambda(x, y) => do
          calls := calls + 1;
          throw new InvalidOperationException("boom");
        end);
      catch
        InvalidOperationException => Console.WriteLine("caught"),
      end try;
      Console.WriteLine(calls);
    end for;
    return 0;
  end Main;
end Program;
)");
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "caught\n1\n";
    expectClean(r, 0, expected);
}
