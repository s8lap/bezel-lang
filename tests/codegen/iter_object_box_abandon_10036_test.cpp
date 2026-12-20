// fix #10036 (§8.6 / §21.4 / §28.9 / §29.7, v0.363): an `Object`-annotated
// `for` variable's per-iteration §8.6 BOX leaked when the consumer ABANDONED
// the iterator mid-loop.
//
// THE DEFECT. §21.4 gives the annotated loop variable the annotated type, and
// §8.6 makes an `Object`-annotated variable over a VALUE-typed element hold a
// BOX — a fresh +1 per ITERATION (§28.9). The release is registered per
// iteration and runs at the end of THAT iteration, so a COMPLETED enumeration
// is clean.
//
// When the enumeration is ABANDONED — the consumer's `break` disposes the
// enumerator while it is suspended INSIDE the body — that per-iteration scope
// end NEVER RUNS, and the abandonment replay (§29.7 "as if the body had exited
// at the suspension point") is what has to give the box back.
//
//   MEASURED on the base (r30-c1), LeakSanitizer, the issue's own repro:
//     "Direct leak of 2400 byte(s) in 100 object(s) allocated from:
//        #1 bz$iter$P05.Program$Gen$MoveNext",
//     i.e. one 24-byte box per abandoned enumeration.
//
// WHY THE REPLAY RELEASED NOTHING. The box lives in the loop variable's own
// slot, and that slot is PROMOTED to the frame's heap spill area when the body
// suspends (the slot is live across the suspension, so it cannot stay a stack
// alloca). The frame's LOCAL FIELD for the loop variable is then dead — the
// promotion moved the value out of it and nothing writes it — while the
// replay's node-keyed path rebinds the disposal to the slot RESTORED from that
// field. So it released NULL and the box leaked.
//
// THE FIX. The abandonment replay releases the box where it LIVES: the spill
// area's field for that slot (the sibling of #9864's construct-extended `case`
// scrutinee temporary, which reads its temporary from the same place). The
// field is nulled after the release, so the release is exactly once.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own stdout and exit code as well as the leak count, so a
// silent zero-fill cannot pass, and each program LOOPS (200 iterations inside
// the program — the issue's own repro), so a 24 B/call leak cannot hide under
// the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Row (A) is RED on the base (the leak count) and
// GREEN with the fix. Row (B) is the DRAINED control — green on the base as
// well, and it is the row that catches the plausible WRONG fixes:
//   * one that releases the box from the frame's LOCAL FIELD (the field is
//     dead, so the leak persists): row (A) stays RED;
//   * one that drops the per-iteration scope-end release and relies on the
//     abandonment replay alone (the replay never runs on a drained
//     enumeration): row (B) goes RED on the leak count;
//   * one that releases the box at the yield instead of at the abandonment:
//     the body's own read of the variable after the resume is a
//     heap-use-after-free: row (B) goes RED under AddressSanitizer.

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired.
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

// ── the issue's REPRO, verbatim in shape: the generator's body is
// `for var x: Object in a do yield return x.ToString(); end for;` — the
// `Object` annotation is what makes the loop variable hold a §8.6 box — and
// the consumer BREAKS out of the enumeration after the first value, so the
// enumeration is abandoned while the generator is suspended inside the body.
// The outer loop runs 200 times, so 200 enumerations are abandoned and 200
// boxes leak on the base (the issue's own repro runs 100 and leaks 100).
const char* kIssueRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Program\n"
    "  public static method Gen(a: Array<int>): IEnumerable<string>\n"
    "    for var x: Object in a do yield return x.ToString(); end for;\n"
    "  end Gen;\n"
    "  public static method Main(): int\n"
    "    var a := new Array<int>(); a.Add(1); a.Add(2); a.Add(3);\n"
    "    var total := 0;\n"
    "    for var k in 0..<200 do\n"
    "      for var s in Gen(a) do total := total + 1; break; end for;\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// ── the DRAINED control: the same program without the `break`, so the
// enumeration runs to exhaustion and every iteration's scope end runs (the
// box is released at the end of each completed iteration). It is green on the
// base as well — it pins that the fix does not move the release off the
// per-iteration scope end, and its AddressSanitizer leg catches a fix that
// releases the box too early (a use-after-free of the loop variable).
const char* kDrainedControl =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Program\n"
    "  public static method Gen(a: Array<int>): IEnumerable<string>\n"
    "    for var x: Object in a do yield return x.ToString(); end for;\n"
    "  end Gen;\n"
    "  public static method Main(): int\n"
    "    var a := new Array<int>(); a.Add(1); a.Add(2); a.Add(3);\n"
    "    var total := 0;\n"
    "    for var k in 0..<200 do\n"
    "      for var s in Gen(a) do total := total + 1; end for;\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// ── the ASYNC ITERATOR twin: the same generator shape as an
// `IAsyncEnumerable<int>`, abandoned by a `break` out of the `await for`.
// The generator yields an INT (a value, so the frame owes no disposal for the
// yielded value) and the loop variable is still `Object`-annotated, so the
// per-iteration §8.6 box is the only heap object in the program. Pre-fix:
// 2400 byte(s) in 100 allocation(s) from the iterator's Resume.
const char* kAsyncIterator =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "import System.Threading.Tasks;\n"
    "public class Program\n"
    "  public static async method Gen(a: Array<int>): IAsyncEnumerable<int>\n"
    "    for var x: Object in a do yield return 1; end for;\n"
    "  end Gen;\n"
    "  public static async method Main(): Task<int>\n"
    "    var a := new Array<int>(); a.Add(1); a.Add(2); a.Add(3);\n"
    "    var total := 0;\n"
    "    for var k in 0..<200 do\n"
    "      await for var s in Gen(a) do total := total + 1; break; end for;\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// (A) The issue's repro: the abandoned enumeration gives the in-flight
// iteration's box back. Pre-fix: 4800 byte(s) in 200 allocation(s) (the
// issue's own 100-iteration program leaks 2400 byte(s) in 100 allocation(s)).
BEZEL_TEST(codegen_iter_object_box_abandon_10036,
           abandoned_enumeration_reclaims_the_in_flight_box_spec_28_9) {
    auto r = runAotChecked(kIssueRepro);
    expectClean(r, 0, "200\n");
}

// (B) The DRAINED control: the completed enumeration stays clean, and the
// box is still released at the end of each iteration. Green on the base as
// well — it is the suite's boundary control for this fix.
BEZEL_TEST(codegen_iter_object_box_abandon_10036,
           drained_enumeration_releases_the_box_per_iteration_spec_28_9) {
    auto r = runAotChecked(kDrainedControl);
    expectClean(r, 0, "600\n");
}

// (C) The ASYNC ITERATOR twin: the same defect in the async iterator's
// abandonment replay (LlvmBackend_Async.cpp). Pre-fix: 2400 byte(s) in 100
// allocation(s) over 100 abandoned `await for` enumerations.
BEZEL_TEST(codegen_iter_object_box_abandon_10036,
           abandoned_async_iterator_reclaims_the_in_flight_box_spec_28_9) {
    auto r = runAotChecked(kAsyncIterator);
    expectClean(r, 0, "200\n");
}
