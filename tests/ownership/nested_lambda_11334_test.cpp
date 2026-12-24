// #11334 (§28.3, §28.10, §27.5, v0.376): a chain of nested lambdas made the
// compiler's OWNERSHIP pass walk every lambda body once per ANCESTOR, so the
// work was exponential in the nesting depth (the issue's own measurement:
// 5/10/15/18/20/22 levels → 1.4/1.3/1.5/5.7/10.9/32.5 s, i.e. about 1.7× per
// level). The hot pass is NOT sema (the issue's hypothesis) — it is the
// ownership pass's two lambda pre-passes (`applyUsingVarBorrowPinInLambdas`,
// #2166, and `applyLambdaBodyDiscardStmtFlags`, #2674), whose FLAT lambda
// collection enumerates "this lambda and every lambda nested in it" at each
// level, so each level re-walked all of its descendants.
//
// THE ROW. The issue's repro shape at 30 levels: on the unfixed compiler the
// compile needs MINUTES (measured here: over 300 s at 30 levels — the AOT
// harness's compile deadline, 120 s, fires first and the row fails); on the
// fixed compiler the same program compiles in a fraction of a second
// (measured: 0.10 s at 30 levels, 0.22 s at 40 — the growth is the program's
// size, not its path count). The row's own limit is therefore generous: the
// program is one that would need minutes before the fix.
//
// §27.5 / §28.3 / §28.10: a lambda's body is its OWN scope, and a nested
// lambda is a value in the enclosing body — so the chain of closures is
// ADMITTED and the program compiles and runs. The verdict itself is pinned by
// the conformance corpus (the harvest lane's case), not here: a control a
// spec sentence decides belongs there, not in a gtest row.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's repro shape: a chain of nested lambdas, each returning the
// next. The program text is built rather than pasted so the two counts
// (the declared type's arrows and the value's lambdas) cannot drift apart —
// a mismatch is a §5.1 "not implicitly convertible" ERROR, not a slow
// compile.
std::string nestedLambdaProgram(int levels) {
    std::string type = "int";
    for (int i = 0; i < levels; ++i) type = "() -> " + type;
    std::string value = "1";
    for (int i = 0; i < levels; ++i) value = "lambda() => " + value;
    return "module M;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    var r: " +
           type + " := " + value +
           ";\n"
           "    Console.WriteLine(\"ok\");\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

BEZEL_TEST(nested_lambda_11334, nested_lambda_chain_compiles_and_runs_spec_27_5) {
    auto r = runAot(nestedLambdaProgram(30));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "ok\n");
}

// #11334 round 2 (§28.3, §17.13, §36.1, v0.376): a discard of a fresh owned
// value INSIDE A NESTED LAMBDA still reclaims at the end of the statement.
//
// WHY THIS ROW EXISTS. The first version of this fix made the ownership
// pass's two lambda pre-passes walk each body ONCE, and it marked the body
// in the flat list as well as in the walker — so the walker found its own
// mark present and returned, and the WHOLE discard pre-pass did NOTHING:
// every `_ := new K(7);` in a lambda body stopped being disposed at the end
// of the discard statement and leaked (measured: the destructor never ran,
// 16 B leaked, with no nesting at all). The mark belongs to the function
// that WALKS the body, and there is exactly one such function per pass.
//
// The row is the NESTED shape on purpose: the plain shape (a discard in a
// first-level lambda body) is already pinned by
// `lambda_body_discard_reclaim_2674.discard_new_box_in_block_lambda_clean`
// and `.discard_in_invoked_lambda_loop_clean` — those two rows are RED under
// the double-mark version and GREEN here and on the pre-fix tree. This row
// pins the nested shape, which no row covered.
//
// §17.13: a `_ := …` discard of a fresh owned producer reclaims at the end
// of the statement (§28.3's "unbound owned temporary"); §36.1: a nested
// closure is a value in the enclosing body, and its body is its own scope.
// The oracle is `runAotChecked` (AOT + ASan/LSan): a leak at exit surfaces
// as `ran == false` with the LSan report in the diagnostics.
BEZEL_TEST(nested_lambda_11334, discard_in_nested_lambda_body_reclaims_spec_17_13) {
    std::string src =
        "module M; "
        "class Box(v: int) "
        "  public V: int := v; "
        "end Box; "
        "class C "
        "  public static method Main(): int "
        "    var f := lambda(): int => do "
        "      var g := lambda(): int => do "
        "        _ := new Box(9); "
        "        return 7; "
        "      end; "
        "      return g(); "
        "    end; "
        "    var sum := 0; "
        "    for var i in 0..15 do "
        "      sum := sum + f(); "
        "    end; "
        "    return sum; "
        "  end Main; "
        "end C;";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 7 * 16);
}
