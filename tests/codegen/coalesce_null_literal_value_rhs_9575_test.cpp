// fix #9575 (§7.7 *Null-coalescing*, v0.361): a `??` whose LEFT operand is
// the `null` LITERAL, over a VALUE-typed right operand, emitted malformed IR
// — the merge PHI mixed a `ptr` with an `i32` — and the compiler aborted with
// an IR-verification failure.
//
// THE DEFECT (MEASURED on r30-c1 = a58e4fade, the staging tip this fix
// branches from). The issue's own repro, verbatim:
//
//     module M;
//     public class Program
//       public static method Main(): int
//         var x: int? := null ?? 5;
//         Console.WriteLine(x ?? 0);
//         return 0;
//       end Main;
//     end Program;
//
// bezelc exits 1 with:
//
//     PHI node operands are not the same type as the result!
//       %2 = phi ptr [ null, %call.cont ], [ 5, %coalesce.rhs ]
//     bezelc: codegen error: IR verification failed (malformed IR emitted;
//     see report above)
//
// THE CAUSE. `lowerCoalesce` has two paths: the NULLABLE-VALUE path (the
// `{i8, T}` carrier, taken when the left operand's type `isNullableValueTy`)
// and the POINTER path (taken otherwise). The `null` LITERAL's type is the
// polymorphic-null annotation, so `isNullableValueTy` was false and the
// POINTER path was taken: the null lowered to a null POINTER while the
// value-typed right operand lowered to an `i32`, and the merge PHI was built
// at `ptr`.
//
// THE FIX. A null-LITERAL left operand makes the join DEGENERATE — the left
// is statically null, so the join has exactly ONE reachable arm and the
// result IS the right operand's value. §7.7's typing agrees (the result type
// of `null ?? e` is `e`'s type — sema: "LHS untyped or null literal — fall
// back to the RHS type"), and §28.3's producers row says a "`null`-literal
// … arm absorbs to the other arm's state (K7.5)". The value the degenerate
// path returns is therefore exactly the value the nullable-value path
// returns for the same right operand: the bare payload `T` when the right
// operand is non-nullable, the `{i8, T}` carrier when it is nullable.
//
// THE ROWS.
//   T1 — the issue's own repro, VERBATIM: the program compiles, runs, and
//        prints 5.
//   T2 — the same join in an ARGUMENT position (`Console.WriteLine(null
//        ?? 5)`): the degenerate join is not a declaration-initializer
//        shape.
//   T3 — the IR-verify row: the module the compiler emits VERIFIES.
//
// ALL THREE ROWS ARE RED ON THE BASE: the base's compiler rejected the
// program with the IR-verification failure, so none of them ran.
//
// The unchanged neighbours (the `y ?? 5` spelling over a null BINDING, the
// `5 ?? 6` spelling over a non-nullable left, the `null ?? "abc"` string
// twin) are GREEN ON THE BASE, so they are not gtest rows: they are in the
// lane's probe directory under corpus-candidates/, for the harvest lane.

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::emitAndVerify;
using bezel::test::runAot;

namespace {

// The issue's own repro, verbatim.
constexpr const char* kRepro =
    "module M;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var x: int? := null ?? 5;\n"
    "    Console.WriteLine(x ?? 0);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// ===========================================================================
// T1 — the issue's own repro, verbatim. §7.7: the join's result is the right
// operand's value, and the declaration lifts it into the `int?` slot.
//
// RED on the base: bezelc exited 1 with "PHI node operands are not the same
// type as the result!" and the program never ran.
// ===========================================================================
BEZEL_TEST(codegen_coalesce_null_literal_value_rhs_9575,
           null_literal_left_over_a_value_typed_rhs_sec_7_7) {
    auto r = runAot(kRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n");
}

// ===========================================================================
// T2 — the same degenerate join in an ARGUMENT position: the result is the
// right operand's value wherever the join appears.
//
// RED on the base: bezelc exited 1 with the IR-verification failure.
// ===========================================================================
BEZEL_TEST(codegen_coalesce_null_literal_value_rhs_9575,
           null_literal_left_in_an_argument_position_sec_7_7) {
    auto r = runAot(
        "module M9575b;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(null ?? 5);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n");
}

// ===========================================================================
// T3 — the IR-verify row: the module the compiler emits for the issue's own
// repro VERIFIES. This is the oracle the defect itself broke (the base's
// module did not verify: "PHI node operands are not the same type as the
// result!"), and it does not depend on the program's runtime behaviour.
//
// RED on the base: `verifies` was false.
// ===========================================================================
BEZEL_TEST(codegen_coalesce_null_literal_value_rhs_9575,
           emitted_module_verifies_sec_7_7) {
    auto r = emitAndVerify(kRepro);
    BEZEL_EXPECT_TRUE(r.lowered);
    BEZEL_EXPECT_TRUE(r.verifies);
}
