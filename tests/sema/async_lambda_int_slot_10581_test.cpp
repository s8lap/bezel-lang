// fix #10581 (§30.6, §30.1, §27.3, §27.1.1, §5.1, v0.361): an `async`
// lambda's FUNCTION TYPE has a task-family return, so a function-typed slot
// whose return is `int` cannot receive it.
//
// §30.6's first sentence: "The function type of an async lambda has a `Task`,
// `Task<T>`, or `OwningTask<T>` return type." §30.6 *Which wrapper, and from
// where* source (2) makes a CLOSED target return slot NAME the wrapper, "and
// the body must conform to the named type exactly as an `async` method's body
// conforms to its declared type under §30.1" — whose declared return is
// itself task-family. §27.1.1's function-type conversion then compares the
// two return slots (the return slot is covariant, §5.1): `Task<int>` does not
// convert to `int`.
//
// MEASURED on r30-c1 (57deb1c2e), on the issue's own repro: BOTH positions
// compiled CLEAN with no diagnostic —
//   * a user call, `Program.Take(f: (int, int) -> int)`, and
//   * `Array<int>.Sort`'s `(T, T) -> int` comparer —
// and the call site then read the closure's `Task<int>` POINTER as the `int`
// (a pointer-sized garbage number, e.g. `57754160`; the value varies per
// run), leaving the array unsorted. The Task the closure produced was never
// awaited, so it leaked as well (1176 byte(s) in 12 allocation(s) under
// ASan/LSan). Every §27.3 target check in the lambda visitor was gated
// `!lam->isAsync`, so the Task wrapper was never compared with the target's
// return slot at all.
//
// The rows below are the FAIL-WITHOUT rows: on the pre-fix base every one of
// these programs COMPILES, so each row fails there (the rejection assertion
// is false, and for the 200-pass row the program runs, prints the garbage
// number and leaks the Tasks). The base-GREEN controls — the same `int` slot
// with a SYNCHRONOUS lambda, and the async lambda at a TASK-FAMILY slot — are
// NOT gtest rows (a base-green control is not a fail-without row); they live
// in the lane's scratch corpus-candidates directory.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's OWN repro, verbatim (§10581).
//
//   module M;
//   public class Program
//     public static method Take(f: (int, int) -> int): int
//       return f(5, 3);
//     end Take;
//     public static method Main(): int
//       var a: Array<int> := [9, 3, 7, 1, 8, 2];
//       a.Sort(async lambda(x, y) => x - y);        // compiles clean; a is left unsorted
//       Console.WriteLine(Program.Take(async lambda(x, y) => x - y));   // prints a pointer-sized garbage number, not 2
//       return 0;
//     end Main;
//   end Program;
const char* kIssueRepro =
    "module M; "
    "public class Program "
    "  public static method Take(f: (int, int) -> int): int "
    "    return f(5, 3); "
    "  end Take; "
    "  public static method Main(): int "
    "    var a: Array<int> := [9, 3, 7, 1, 8, 2]; "
    "    a.Sort(async lambda(x, y) => x - y); "
    "    Console.WriteLine(Program.Take(async lambda(x, y) => x - y)); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The issue's repro with the two operations inside a 200-pass loop. On the
// pre-fix base this program COMPILES and RUNS: it prints 200 pointer-sized
// garbage numbers and leaks 200 Tasks (one per `Take` call). With the fix it
// is rejected before it runs — so the loop never executes, nothing is
// printed, and nothing leaks.
const char* kIssueReproLoop200 =
    "module M; "
    "public class Program "
    "  public static method Take(f: (int, int) -> int): int "
    "    return f(5, 3); "
    "  end Take; "
    "  public static method Main(): int "
    "    var i: int := 0; "
    "    while i < 200 do "
    "      var a: Array<int> := [9, 3, 7, 1, 8, 2]; "
    "      a.Sort(async lambda(x, y) => x - y); "
    "      Console.WriteLine(Program.Take(async lambda(x, y) => x - y)); "
    "      i := i + 1; "
    "    end; "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The USER-CALL half alone: `Take`'s `(int, int) -> int` formal.
const char* kUserCallHalf =
    "module M; "
    "public class Program "
    "  public static method Take(f: (int, int) -> int): int "
    "    return f(5, 3); "
    "  end Take; "
    "  public static method Main(): int "
    "    Console.WriteLine(Program.Take(async lambda(x, y) => x - y)); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The `Array<int>.Sort` half alone: the comparer's `(T, T) -> int` formal
// (stdlib §4.4).
const char* kSortHalf =
    "module M; "
    "public class Program "
    "  public static method Main(): int "
    "    var a: Array<int> := [9, 3, 7, 1, 8, 2]; "
    "    a.Sort(async lambda(x, y) => x - y); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The diagnostic's own text, as fragments: the row pins the RULE, not merely
// "some error". `§30.6` is the section that fixes the async form's return
// type; `§27.1.1` is the function-type conversion that refuses the
// `Task<int>` -> `int` return-slot coercion.
const char* kDiagFragment = "target return type must be `Task`";
const char* kDiagSection = "\xc2\xa7""30.6";

// The whole diagnostic text of every diagnostic in `r`, newline-joined.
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

// The program was REJECTED at compile time: it never ran, so it produced no
// output and no exit code, and it leaked nothing.
void rejectedBeforeItRan(const JitResult& r) {
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kDiagFragment));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kDiagSection));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "");
    assertNoLeak(r);
}

}  // namespace

// Row 1 — THE ISSUE'S OWN REPRO. Pre-fix this compiled CLEAN and the call
// site read the closure's `Task<int>` pointer as the `int`. Post-fix it is
// rejected at compile time, with the §30.6 diagnostic, at a real source
// location, and NOTHING RUNS (so there is no stdout, no exit code and no
// leaked Task).
//
// This is the FAIL-WITHOUT row: on the pre-fix base the program compiles, so
// `failedAtCompileTimeWithRealLocation` is false and the row FAILS.
BEZEL_TEST(async_lambda_int_slot_10581, issue_repro_rejected_at_compile_time) {
    auto r = runAot(kIssueRepro);
    rejectedBeforeItRan(r);
}

// Row 2 — the issue's repro with the two operations inside a 200-pass loop.
// Pre-fix this program COMPILES and RUNS: it prints 200 pointer-sized
// garbage numbers and leaks 200 Tasks (one per `Take` call). Post-fix it is
// rejected before it runs, so the loop never executes, nothing is printed,
// and nothing leaks.
BEZEL_TEST(async_lambda_int_slot_10581, issue_repro_200_pass_loop_rejected_before_it_runs) {
    auto r = runAot(kIssueReproLoop200);
    rejectedBeforeItRan(r);
}

// Row 3 — the USER-CALL half alone: `Take`'s `(int, int) -> int` formal. The
// comparer and the user call agree (one rule, §22.6), so both are rejected
// the same way.
BEZEL_TEST(async_lambda_int_slot_10581, user_call_int_slot_rejected) {
    auto r = runAot(kUserCallHalf);
    rejectedBeforeItRan(r);
}

// Row 4 — the `Array<int>.Sort` half alone: the comparer's `(T, T) -> int`
// formal (stdlib §4.4).
BEZEL_TEST(async_lambda_int_slot_10581, sort_comparer_int_slot_rejected) {
    auto r = runAot(kSortHalf);
    rejectedBeforeItRan(r);
}
