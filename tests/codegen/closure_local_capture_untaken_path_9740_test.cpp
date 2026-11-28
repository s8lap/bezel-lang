// Codegen - #9740 / §27.5 + §28.9 (v0.360).
//
// THE ISSUES. A function-typed local `r` that a lambda captures gets no
// ordinary scope-end release (the escape walk reads any capture as a way
// out): its one reference goes to the first capturing env, or to an
// owner-scope entry the capture site registers. Both start AT THE CAPTURE
// SITE. So a path that never ran the site left `r`'s closure (64 B, its env,
// its cell) in the frame's own slot with nobody to give it back:
//   #9740  a `return` lowered BEFORE the capture site (this file);
//   #9747  a lambda stored into a class field on a TAKEN branch only
//          (closure_local_capture_untaken_path_9747_test.cpp).
// This is the closure twin of #9696 (the `string` case, fixed by a PENDING
// owner-scope release registered at the declaration).
//
// THE RULE. §27.5: a captured variable lives as long as its declaring scope,
// including on a path that never formed the closure. §28.9: every
// runtime-managed reference is released exactly once, when its last holder
// lets go.
//
// #9741 (OPEN, filed separately): the 8-byte capture CELL of a local that an
// ESCAPING lambda captures is not reclaimed; the one row that stores the
// capturer into a field bounds the leak to one cell per call.
//
// `runAotChecked` runs the program under ASan/LSan, so a use-after-free, a
// double release and a leak all flip `r.ran`; stdout pins the values.
//

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// A sync `Use(n): () -> int` with a `Holder` class carrying a function-typed
// field; Main calls it 200 times (n = 0..3 in turn) and sums the results.
std::string syncProgram(const std::string& useBody) {
    return
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int := lambda() => 0;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Use(n: int): () -> int\n" +
        useBody +
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      var f := Use(j mod 4);\n"
        "      total := total + f();\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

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

void expectClean(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    didNotCrash(r, 0, out);
    assertNoLeak(r);
}

// The escaping-capture shapes still leak the 8-byte capture CELL of `r`
// (#9741), once per call that reached the capture site: `maxCells` calls. The
// stdout must be right, the run must not trip ASan (no use-after-free, no
// over-release), and the leak must be NO MORE than those cells: each leaked
// closure adds 64 B + its env + its cell on top. A fix of #9741 only
// tightens this.
void expectOnlyCellsLeak(const std::string& src, const std::string& out,
                         unsigned long long maxCells) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected at most " << maxCells
                  << " cell(s) of 8 bytes)\n";
    BEZEL_EXPECT_TRUE(!sawSummary || leakedAllocs <= maxCells);
    BEZEL_EXPECT_TRUE(!sawSummary || leakedBytes <= maxCells * 8ull);
}

}  // namespace

// ---------------------------------------------------------------------------
// #9740: a `return` lowered before the capture site.
// ---------------------------------------------------------------------------

// The issue's repro: `return` for n = 0 comes before `w`, the lambda that captures `r`. Expected sum 16250.
BEZEL_TEST(closure_local_capture_untaken_path_9740,
           issue_repro_early_return_before_capture_spec_27_5) {
    expectClean(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    if n = 0 then\n"
        "      return lambda() => 7;\n"
        "    end if;\n"
        "    var w := lambda() => r() + 100;\n"
        "    var x := r() + w();\n"
        "    return lambda() => x;\n"), "16250\n");
}

// Two early returns before the capture. Expected sum 11450.
BEZEL_TEST(closure_local_capture_untaken_path_9740,
           two_early_returns_before_capture_spec_27_5) {
    expectClean(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    if n = 0 then\n"
        "      return lambda() => 7;\n"
        "    end if;\n"
        "    if n = 1 then\n"
        "      return lambda() => 8;\n"
        "    end if;\n"
        "    var w := lambda() => r() + 100;\n"
        "    var x := r() + w();\n"
        "    return lambda() => x;\n"), "11450\n");
}

// An early return precedes the field store. Expected sum 2750.
BEZEL_TEST(closure_local_capture_untaken_path_9740,
           early_return_before_field_store_spec_27_5) {
    expectOnlyCellsLeak(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var h := new Holder();\n"
        "    if n = 0 then\n"
        "      return lambda() => 7;\n"
        "    end if;\n"
        "    h.F := lambda() => r() + 10;\n"
        "    var x := r() + h.F();\n"
        "    return lambda() => x;\n"), "2750\n", 150);
}

// `r` is an ALIAS of another closure local (it owns a reference of its own); the early return precedes the capture. Expected sum 16700.
BEZEL_TEST(closure_local_capture_untaken_path_9740,
           alias_closure_local_early_return_before_capture_spec_28_9) {
    expectClean(syncProgram(
        "    var b := lambda() => n + 1;\n"
        "    var r := b;\n"
        "    if n = 0 then\n"
        "      return lambda() => 7;\n"
        "    end if;\n"
        "    var w := lambda() => r() + 100;\n"
        "    var x := r() + w() + b();\n"
        "    return lambda() => x;\n"), "16700\n");
}

// The capture sits in a block that only some calls enter: the others never form the lambda. Expected sum 5400.
BEZEL_TEST(closure_local_capture_untaken_path_9740,
           capture_in_untaken_block_spec_27_5) {
    expectClean(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var x := 0;\n"
        "    if n > 2 then\n"
        "      var w := lambda() => r() + 100;\n"
        "      x := w();\n"
        "    end if;\n"
        "    return lambda() => x + 1;\n"), "5400\n");
}
