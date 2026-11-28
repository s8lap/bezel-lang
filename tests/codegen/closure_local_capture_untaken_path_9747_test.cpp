// Codegen - #9747 / §27.5 + §28.9 (v0.360).
//
// THE ISSUES. A function-typed local `r` that a lambda captures gets no
// ordinary scope-end release (the escape walk reads any capture as a way
// out): its one reference goes to the first capturing env, or to an
// owner-scope entry the capture site registers. Both start AT THE CAPTURE
// SITE. So a path that never ran the site left `r`'s closure (64 B, its env,
// its cell) in the frame's own slot with nobody to give it back:
//   #9740  a `return` lowered BEFORE the capture site
//          (closure_local_capture_untaken_path_9740_test.cpp);
//   #9747  a lambda stored into a class field on a TAKEN branch only, so the
//          untaken calls never captured `r`.
// This is the closure twin of #9696 (the `string` case, fixed by a PENDING
// owner-scope release registered at the declaration).
//
// THE RULE. §27.5: a captured variable lives as long as its declaring scope,
// including on a path that never formed the closure. §28.9: every
// runtime-managed reference is released exactly once, when its last holder
// lets go.
//
// `runAotChecked` runs the program under ASan/LSan, so a use-after-free, a
// double release and a leak all flip `r.ran`; stdout pins the values.
//
// #9741 (OPEN, filed separately): the 8-byte capture CELL of a local that an
// ESCAPING lambda captures is not reclaimed. The #9747 rows therefore bound
// the leak to one cell per call that reached the capture, which is a number
// the closure leak (64 B closure + env + cell per call) exceeds by far.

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
// #9747: the capturing lambda is stored into a field on a taken branch.
// ---------------------------------------------------------------------------

// The issue's repro. `r` is captured only when n > 1. Expected sum 1850.
BEZEL_TEST(closure_local_capture_untaken_path_9747,
           issue_repro_field_store_on_taken_branch_spec_27_5) {
    expectOnlyCellsLeak(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var h := new Holder();\n"
        "    if n > 1 then\n"
        "      h.F := lambda() => r() + 10;\n"
        "      _ := h.F();\n"
        "    end if;\n"
        "    var x := r() + h.F();\n"
        "    return lambda() => x;\n"), "1850\n", 100);
}

// The `if` has an `else` arm that stores a lambda not capturing `r`. Expected sum 1900.
BEZEL_TEST(closure_local_capture_untaken_path_9747,
           field_store_in_then_arm_other_arm_does_not_capture_spec_27_5) {
    expectOnlyCellsLeak(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var h := new Holder();\n"
        "    if n > 1 then\n"
        "      h.F := lambda() => r() + 10;\n"
        "    else\n"
        "      h.F := lambda() => n;\n"
        "    end if;\n"
        "    var x := r() + h.F();\n"
        "    return lambda() => x;\n"), "1900\n", 100);
}

// The capturer is stored on a taken branch and overwritten there: the env that took `r` dies while the frame still runs. Expected sum 1000.
BEZEL_TEST(closure_local_capture_untaken_path_9747,
           field_store_then_overwrite_on_taken_branch_spec_28_9) {
    expectOnlyCellsLeak(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var h := new Holder();\n"
        "    if n > 1 then\n"
        "      h.F := lambda() => r() + 10;\n"
        "      h.F := lambda() => 5;\n"
        "    end if;\n"
        "    var x := r() + h.F();\n"
        "    return lambda() => x;\n"), "1000\n", 100);
}

// The capturer is a local holder assigned on a taken branch, not a field. Expected sum 1850.
BEZEL_TEST(closure_local_capture_untaken_path_9747,
           local_holder_assigned_on_taken_branch_spec_27_5) {
    expectOnlyCellsLeak(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => 0;\n"
        "    if n > 1 then\n"
        "      w := lambda() => r() + 10;\n"
        "    end if;\n"
        "    var x := r() + w();\n"
        "    return lambda() => x;\n"), "1850\n", 100);
}

// The capture is made by a lambda NESTED in the stored one. Expected sum 950.
BEZEL_TEST(closure_local_capture_untaken_path_9747,
           nested_lambda_in_the_stored_capturer_spec_27_5) {
    expectOnlyCellsLeak(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var h := new Holder();\n"
        "    if n > 1 then\n"
        "      h.F := lambda() => (lambda() => r() + 1)();\n"
        "    end if;\n"
        "    var x := r() + h.F();\n"
        "    return lambda() => x;\n"), "950\n", 100);
}

// The store sits in a loop under the `if`: every pass forms an env, the frame's reference is given back once. Expected sum 950.
BEZEL_TEST(closure_local_capture_untaken_path_9747,
           field_store_in_a_loop_under_a_branch_spec_28_9) {
    expectOnlyCellsLeak(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var h := new Holder();\n"
        "    for var i in 0 ..< 2 do\n"
        "      if n > 1 then\n"
        "        h.F := lambda() => r() + i;\n"
        "      end if;\n"
        "    end for;\n"
        "    var x := r() + h.F();\n"
        "    return lambda() => x;\n"), "950\n", 100);
}
