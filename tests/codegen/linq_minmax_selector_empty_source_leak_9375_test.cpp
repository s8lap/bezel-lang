// Regression tests for issue #9375 — the SELECTOR `Min`/`Max` over an EMPTY
// source leaks the selector's closure cell when the empty-source guard
// throws `InvalidOperationException`.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §5 (v0.360): "On an **empty source**: `Sum` (both forms, §5.1's
//     no-selector included) returns the zero of its result type …; `Min`/`Max`
//     — selector and no-selector forms alike — and `Average` raise
//     `InvalidOperationException` …".
//   * spec §28.9 (v0.360): every heap object is disposed EXACTLY ONCE — the
//     exception path does not skip the discharge. The closure cell the eager
//     operator's call site minted is a +1 transient the CALL SITE solely owns
//     (fix #9012's producer discipline: the eager operators "invoke the
//     callback during the call and retain nothing"), so the call site must
//     release it — including on the edge where the call raises.
//
// THE DEFECT (MEASURED on the base, r30-c1 @ bc729a887, with the issue's own
// repro — an `Array<double>` receiver and the selector `lambda(x) => x`).
//
//   * the program printed `ioe` (correct) and then LeakSanitizer reported
//     "Direct leak of 64 byte(s) in 1 object(s)" — one `calloc`'ed closure
//     cell, 64 B, per throw;
//   * over 201 throws: 12 864 B leaked in 201 allocations.
//
// The defect site was `src/codegen/LlvmBackend_Calls.cpp`'s
// `Emitter::tryLowerCollectionInstanceCall`, the SELECTOR `Min`/`Max` arms:
// `lowerLinqLambda` mints the closure cell BEFORE the empty-source guard, and
// the cell's release (`emitClosureRelease`) is emitted at the arm's LOOP-END
// — which the throw edge never reaches. A throw leaves the function, so the
// scope-end release is unreachable and the cell leaks.
//
// ⇒ EVERY ROW HERE IS RED ON THE BASE (the sanitizer fires, so the program
// exits non-zero) and GREEN after the fix: the guard's own block discharges
// the cell and THEN raises, so the evaluation order is unchanged and only the
// missing discharge is added.
//
// The rows go through `runAotChecked`, which arms LeakSanitizer BY
// CONSTRUCTION (`detectLeaks=true` is a hardcoded argument of that helper —
// the `runAotCheckedLenient` sibling passes `false` and would be a VACUOUS
// oracle for a leak row).

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

// One empty-source throw per iteration, counting the catches. The COUNT is
// printed so a row asserts the throw behaviour as well as the absence of the
// leak; a silent change in how many throws happen would show up here.
//
// `for var i in 0 .. 200` is INCLUSIVE — 201 iterations (the neighbouring
// rows in `aggregate_string_accumulator_discharge_6395_test.cpp` count 101
// for `0 .. 100`).
std::string progLoop(const std::string& decl, const std::string& call) {
    return "module M;\n"
           "public class Program\n"
           "  public static method Main()\n"
           "    var caught := 0;\n"
           "    for var i in 0 .. 200 do\n"
           "      var a :=" + decl + ";\n"
           "      try\n"
           "        Console.WriteLine(" + call + ");\n"
           "      catch InvalidOperationException =>\n"
           "        caught := caught + 1;\n"
           "      end;\n"
           "    end;\n"
           "    Console.WriteLine(caught);\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// The issue's own program, looped: 201 throws, each of which must release the
// selector's closure cell.
//
// MEASURED on the base: 12 864 B leaked in 201 allocations (64 B per throw),
// so LeakSanitizer fired and the program exited non-zero.
BEZEL_TEST(linq_minmax_selector_empty_source_leak_9375,
           max_over_an_empty_source_with_a_selector_leaks_no_closure_cell) {
    auto r = runAotChecked(progLoop("new Array<double>()",
                                    "a.Max(lambda(x) => x)"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "201\n");
}

// The SAME defect in the POINTER-`U` arm: a `string` `U` is compared with the
// §9.6 ordinal relation, but the closure cell is minted by the same
// `lowerLinqLambda` call and released by the same unreachable loop-end.
//
// MEASURED on the base: 64 B leaked in 1 allocation (one throw).
BEZEL_TEST(linq_minmax_selector_empty_source_leak_9375,
           max_over_an_empty_source_with_a_string_selector_leaks_no_closure_cell) {
    auto r = runAotChecked(progLoop("new Array<double>()",
                                    "a.Max(lambda(x) => x.ToString())"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "201\n");
}

// The SAME defect in the DECIMAL-`U` arm (stdlib §5.1's `decimal` selector
// form): its own `lowerLinqLambda` call, its own loop-end release.
//
// MEASURED on the base: 64 B leaked in 1 allocation (one throw).
BEZEL_TEST(linq_minmax_selector_empty_source_leak_9375,
           max_over_an_empty_source_with_a_decimal_selector_leaks_no_closure_cell) {
    auto r = runAotChecked(progLoop("new Array<decimal?>()",
                                    "a.Max(lambda(x) => x ?? 9999.0m)"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "201\n");
}
