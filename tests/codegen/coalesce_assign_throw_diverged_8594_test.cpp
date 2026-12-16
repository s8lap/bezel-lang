// fix #8594 (§17.12 *The `throw` expression* / §6.6 *Compound assignments* /
// §7.7 *Null-coalescing*, v0.361): `x ??= throw …` emitted MALFORMED IR —
// "Terminator found in the middle of a basic block!" — because the `??=`
// lowering kept emitting the store sequence after the right operand had
// already TERMINATED the block.
//
// THE DEFECT (MEASURED on r30-c1 = a58e4fade, the staging tip this fix
// branches from). §17.12: "`throw expr` raises the supplied exception … Valid
// in any expression position."; §6.6: "`x ??= e` assigns `e` only when `x`'s
// current value is null"; §7.7: "The compound form `??=` evaluates its
// right-hand side, and invokes the setter, only when the assignment occurs".
//
// The issue's own repro, verbatim:
//
//     module M;
//     import System;
//     public class Program
//       public static method Main()
//         var s: string? := "v";
//         s ??= throw new InvalidOperationException("no");
//         Console.WriteLine(s ?? "none");
//       end Main;
//     end Program;
//
// bezelc exits 1 with:
//
//     Terminator found in the middle of a basic block!
//     label %coaleq.do
//     bezelc: codegen error: IR verification failed (malformed IR emitted;
//     see report above)
//
// The emitted IR (BEZEL_DUMP_IR=1) was:
//
//     coaleq.do:
//       %3 = call ptr @calloc(i64 1, i64 72)       ; the exception object
//       ...
//       br label %propagate                       ; the throw's TERMINATOR
//       call void @bz_string_retain(ptr poison)   ; <- AFTER the terminator
//       store ptr poison, ptr %0, align 8          ; <- AFTER the terminator
//       br label %coaleq.end                      ; <- AFTER the terminator
//
// THE CAUSE. The `??=` arm lowers the right operand INSIDE the null branch
// (`coaleq.do`) and then emits the store sequence — the §28.9 retains and the
// store itself — UNCONDITIONALLY. A DIVERGING right operand (§17.12's
// `throw`) leaves that block terminated, so every instruction of the store
// sequence landed after the terminator.
//
// THE FIX. §6.6/§7.7: the right operand runs only when the target is null,
// and when it DIVERGES the assignment NEVER HAPPENS — control leaves the
// frame through the throw. So the store sequence is SKIPPED when the right
// operand diverged, and `coaleq.end` keeps only the not-null path's edge
// (the shape the `??` binary lowering already gives a diverging right
// operand: LlvmBackend_Exprs2.cpp's `rhsDiverged` arm).
//
// THE ROWS.
//   T1 — the issue's own repro, VERBATIM: the target is NON-NULL, so the
//        right operand is never evaluated (§7.7) and the program prints `v`.
//   T2 — the NULL target: the right operand runs and THROWS, so the
//        assignment never happens and the target keeps its null value.
//   T3 — the VALUE-TYPED target sibling (`var i: int? := 3;`): the right
//        operand is still never evaluated.
//   T4 — the IR-verify row: the module the compiler emits VERIFIES.
//
// ALL FOUR ROWS ARE RED ON THE BASE: the base's compiler rejected the
// program (IR verification) or crashed it, so none of them ran.

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::emitAndVerify;
using bezel::test::runAot;

namespace {

// The issue's own repro, VERBATIM.
constexpr const char* kRepro =
    "module M;\n"
    "import System;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var s: string? := \"v\";\n"
    "    s ??= throw new InvalidOperationException(\"no\");\n"
    "    Console.WriteLine(s ?? \"none\");\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// ===========================================================================
// T1 — the issue's own repro, verbatim. §7.7: "the right operand is evaluated
// only when the left operand's value is `null`" — the target holds `v`, so
// the throw never runs and the program prints `v`.
//
// RED on the base: bezelc exited 1 with "Terminator found in the middle of a
// basic block!" and the program never ran.
// ===========================================================================
BEZEL_TEST(codegen_coalesce_assign_throw_diverged_8594,
           non_null_target_never_evaluates_the_throwing_rhs_sec_7_7) {
    auto r = runAot(kRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "v\n");
}

// ===========================================================================
// T2 — the NULL target: the right operand runs and THROWS, and the
// assignment NEVER HAPPENS (§6.6), so the target keeps its null value. The
// throw is caught so the row's expectation is the program's own output.
//
// RED on the base: the compile failed with the IR-verification error.
// ===========================================================================
BEZEL_TEST(codegen_coalesce_assign_throw_diverged_8594,
           null_target_raises_and_the_assignment_never_happens_sec_6_6) {
    auto r = runAot(
        "module M8594b;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var s: string? := null;\n"
        "    try\n"
        "      s ??= throw new InvalidOperationException(\"no\");\n"
        "    catch\n"
        "      InvalidOperationException => Console.WriteLine(\"caught\");\n"
        "    end;\n"
        "    Console.WriteLine(s ?? \"none\");\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "caught\nnone\n");
}

// ===========================================================================
// T3 — the VALUE-TYPED target sibling (`var i: int? := 3;`), the issue's own
// second measurement: the right operand is still never evaluated, and the
// target keeps its value.
//
// RED on the base: the compile failed with the IR-verification error.
// ===========================================================================
BEZEL_TEST(codegen_coalesce_assign_throw_diverged_8594,
           value_typed_target_never_evaluates_the_throwing_rhs_sec_7_7) {
    auto r = runAot(
        "module M8594c;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i: int? := 3;\n"
        "    i ??= throw new InvalidOperationException(\"no\");\n"
        "    Console.WriteLine(i ?? 0);\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "3\n");
}

// ===========================================================================
// T4 — the IR-verify row: the module the compiler emits for the issue's own
// repro VERIFIES. This is the oracle the defect itself broke (the base's
// module did not verify: "Terminator found in the middle of a basic block!"),
// and it does not depend on the program's runtime behaviour.
//
// RED on the base: `verifies` was false.
// ===========================================================================
BEZEL_TEST(codegen_coalesce_assign_throw_diverged_8594,
           emitted_module_verifies_sec_17_12) {
    auto r = emitAndVerify(kRepro);
    BEZEL_EXPECT_TRUE(r.lowered);
    BEZEL_EXPECT_TRUE(r.verifies);
}
