// fix #10451 (§27.5 / §28.9 / §29.7, v0.363): a `for` LOOP VARIABLE captured
// by a lambda inside an ITERATOR body leaked its §27.5 capture cell when the
// enumeration was ABANDONED.
//
// THE DEFECT. §27.5 gives a captured variable ONE heap cell per binding, and
// the cell lives as long as the DECLARING scope. Inside an iterator body that
// scope is the loop body's own scope, whose end frees the cell (the
// `boxedCellFree` arm of `emitDisposals`). The ITERATOR FRAME, however, holds
// the cell across the body's suspensions: the per-suspend spill writes the
// cell holder into the frame's field and the resume restores it from there,
// so the frame owns a reference to the cell — and the scope end was the only
// thing that could end it.
//
// When the consumer ABANDONS the enumeration (a `break` in the `for` over the
// enumerable), the enumerator is disposed while it is suspended INSIDE the
// body, so the body's scope end never runs and NOTHING frees the cell.
//
//   MEASURED on the base (r30-c1), LeakSanitizer, 200 abandoned calls:
//     "SUMMARY: AddressSanitizer: 800 byte(s) leaked in 200 allocation(s)",
//     the allocation site `bz$iter$M.Program$Gen$MoveNext` — one 4-byte `int`
//     cell per abandoned enumeration.
//
// THE FIX. Two halves, in the compiler's own terms:
//
//   * the scope end now nulls the FRAME's copy of the cell holder (the field
//     the per-suspend spill writes) at the same moment it frees the cell
//     (LlvmBackend_Disposal.cpp), so the frame field is an exact "the cell is
//     live" indicator — a non-null field is a cell nobody has reclaimed (the
//     scope end never ran), and a null field is one the scope end already
//     reclaimed;
//   * the iterator's Dispose reclaims the frame's own reference to such a
//     cell (LlvmBackend_Iterators.cpp), running AFTER every disposal the
//     frame owes — the captured VALUE inside the cell is disposed THROUGH the
//     cell, so the cell must not be freed before that.
//
// WHAT THIS FILE DOES NOT CLAIM. The DRAINED variant of the issue's program
// still leaks (400 allocations over 200 calls): that is a DIFFERENT cell — the
// PARAMETER's, re-allocated on every resume into the lambda-creating state —
// and it is not this issue's defect (#9090 is the parameter twin). The
// loop-variable cell IS released at the end of every iteration there, so the
// drained variant is green on the base as well: it is a CONTROL, and it lives
// in the harvest lane's corpus-candidates, not here.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own stdout and exit code as well as the leak count, so a
// silent zero-fill cannot pass, and each program LOOPS (200 iterations inside
// the program — the issue's own repro), so a 4 B/call leak cannot hide under
// the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Both rows below are RED on the base (the leak
// count) and GREEN with the fix. A plausible WRONG fix — one that frees the
// frame's cell without the scope end nulling the frame's copy — is a DOUBLE
// free on the drained path (ASan: "attempting double-free"), so the fix must
// keep the two halves together.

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

// ── the issue's REPRO, verbatim: the loop variable AND the parameter are
// captured, and the consumer breaks out of the enumeration. `Gen` yields 1
// first, so the break happens BEFORE the lambda is ever created — the cell
// that leaks is the LOOP VARIABLE's, allocated at the top of the body.
const char* kIssueRepro =
    "module M;\n"
    "import System;\n"
    "public class Program\n"
    "  public static method Gen(n: int): IEnumerable<int>\n"
    "    for var i in 0 ..< 3 do\n"
    "      yield return 1;\n"
    "      var k := lambda() => i + n;\n"
    "      yield return k();\n"
    "    end for;\n"
    "  end Gen;\n"
    "  public static method Run(n: int): int\n"
    "    var t := 0;\n"
    "    for var v in Gen(n) do\n"
    "      t := t + v;\n"
    "      break;\n"
    "    end for;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    var sum := 0;\n"
    "    for var i in 0 ..< 200 do sum := sum + Run(i); end for;\n"
    "    Console.WriteLine(sum); return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// ── the LOOP VARIABLE alone (the issue's "not only function-typed" claim):
// the parameter is not captured, so the only cell in the program is the loop
// variable's. Pre-fix: 800 byte(s) in 200 allocation(s).
const char* kLoopVarOnly =
    "module M;\n"
    "import System;\n"
    "public class Program\n"
    "  public static method Gen(n: int): IEnumerable<int>\n"
    "    for var i in 0 ..< 3 do\n"
    "      yield return 1;\n"
    "      var k := lambda() => i;\n"
    "      yield return k();\n"
    "    end for;\n"
    "  end Gen;\n"
    "  public static method Run(n: int): int\n"
    "    var t := 0;\n"
    "    for var v in Gen(n) do\n"
    "      t := t + v;\n"
    "      break;\n"
    "    end for;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    var sum := 0;\n"
    "    for var i in 0 ..< 200 do sum := sum + Run(i); end for;\n"
    "    Console.WriteLine(sum); return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// (A) The issue's repro: the abandoned enumeration reclaims the loop
// variable's capture cell. Pre-fix: 800 byte(s) in 200 allocation(s).
BEZEL_TEST(codegen_iter_captured_loop_var_cell_reclaim_10451,
           abandoned_enumeration_reclaims_the_loop_var_cell_spec_27_5) {
    auto r = runAotChecked(kIssueRepro);
    expectClean(r, 0, "200\n");
}

// (B) The loop variable alone: the same defect, one cell in the program.
// Pre-fix: 800 byte(s) in 200 allocation(s).
BEZEL_TEST(codegen_iter_captured_loop_var_cell_reclaim_10451,
           abandoned_enumeration_reclaims_the_only_cell_spec_27_5) {
    auto r = runAotChecked(kLoopVarOnly);
    expectClean(r, 0, "200\n");
}
