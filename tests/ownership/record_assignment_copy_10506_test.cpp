// Regression test for issue #10506 — a whole-record ASSIGNMENT copy
// (`c := b;`) out of a scope bit-copies a function-typed member that was
// stored from a local of the inner scope; the local's own scope-end release
// frees the closure cell, and the outer record's member dangles.
//
// THE DEFECT. A record copied OUT of a scope by an ASSIGNMENT keeps a
// function-typed member that was stored from a local of the inner scope.
// §9 (v0.361): "Records have value semantics: assignment copies the value";
// §9.7 (v0.361): records support only copy semantics. So the copy must hold
// its OWN copy of the function value — the same rule the DECLARATION copy
// (`var c := b;`) already follows, since the lane-G fix: a copy takes a
// reference per function-typed component and releases it at its own scope end.
//
// The assignment form had no analogue: the bit-copy took no reference, the
// inner local's scope-end release freed the cell the outer record's member
// named, and the outer record's later read was a heap-use-after-free
// (MEASURED on r30-c1 a936237db: SIGSEGV on the plain build, and under
// AddressSanitizer a heap-use-after-free in the read of `c.F(1)`).
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. The row asserts
// the program's own output AND that LeakSanitizer counted nothing, so a
// silent zero-fill cannot pass and a "fix" that only trades the use-after-free
// for a leak cannot pass either. The program LOOPS (200 iterations, the
// issue's own measurement), so neither error can hide under the noise.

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

// THE REGRESSION ROW: the issue's own repro, verbatim.
//
// `b` is a record local of the loop body; `b.F := gl` stores a function-typed
// LOCAL into its function-typed component; `c := b` copies the whole record
// out of the loop body into a record local that outlives it; `b.F(2)` reads
// the stored component inside the body; after the loop `c.F(1)` reads the
// OUTER record's copy of the same component.
//
// Total: 200 iterations of `b.F(2)` = `gl(2)` = 11, then `c.F(1)` = `gl(1)`
// = 10: 2200 + 10 = 2210.
//
// RED on the base (r30-c1 a936237db): the copy took no reference, so `gl`'s
// scope-end release freed the cell `c.F` names — a heap-use-after-free in the
// read of `c.F(1)` (SIGSEGV on the plain build). GREEN with the fix.
BEZEL_TEST(record_assignment_copy_10506,
           whole_record_assignment_copy_out_of_a_scope_keeps_its_own_function_component) {
    const std::string src =
        "module P; "
        "import System; "
        "record B1 "
        "  public F: (int) -> int := lambda(x: int) => x + 1; "
        "end B1; "
        "public class Program "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    var c := new B1(); "
        "    for var i in 0..<200 do "
        "      var b := new B1(); "
        "      var gl := lambda(x: int) => x + 9; "
        "      b.F := gl; "
        "      c := b; "
        "      acc := acc + b.F(2); "
        "    end; "
        "    acc := acc + c.F(1); "
        "    Console.WriteLine(acc); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "2210\n");
}
