// Codegen — §22.5 / §14.5 / #9328: a REORDERED named argument with an
// INFERRED type argument must not specialise a generic method at the wrong T.
//
// THE RULE. §22.5 (v0.361), *Optional parameters and named arguments*:
// "Named arguments may appear in any order after positional arguments. Each
// supplied argument binds exactly one parameter and each parameter is bound
// by at most one supplied argument" — a NAMED argument binds the parameter it
// NAMES, whatever its written position. §14.5 (v0.361), *Type-argument
// inference for generic methods*, *Inputs and phases*: "Inference runs after
// arity filtering and named-argument binding (§22.5) fix the argument-to-
// parameter correspondence; omitted optional parameters contribute nothing."
// So the §14.5 phase-1 unification runs against the §22.5 CORRESPONDENCE.
//
// THE DEFECT (#9328, MEASURED on the base r30-c1 @ 1c10dfbaf). Both sides of
// the inference paired an argument with a parameter BY POSITION instead of by
// the §22.5 binding:
//
//   * sema, `ExprTC::typeCall`'s §14.5 phase-1 unification
//     (src/sema/ExprTypecheck_Calls.cpp) unified `md->params[pi]` with
//     `ce.args[pi]` — the argument at the parameter's WRITTEN INDEX;
//   * codegen, `Emitter::applyMethodGenericSubst`
//     (src/codegen/LlvmBackend_Calls2.cpp) unified `md->params[pi]` with
//     `call.args[pi]` for the same reason.
//
// So `G.Show(n := 7, x := 2.5)` — `Show<T>(x: T, n: int)`, where T is
// mentioned only by `x` — bound T to the argument `7` (an `int`) instead of
// to the argument `2.5` (a `double`), and the callee body was monomorphized
// at T = int. MEASURED on the base:
//
//   A reordered 2p: -1652957184/7     <- a double's bits read as an int
//   B reordered 2p str: 3953120/7     <- a string pointer's bits read as an int
//   C in-order 2p: 2.5/7              <- the control (green on the base)
//   D reordered 3p: -1652826112/7/0
//   E reordered 3p m: -1652826048/7/3
//   F explicit: 2.5/7                <- the explicit `<double>` control
//
// and a T-RETURNING method reached the IR verifier: the specialisation's
// RETURN type came out `i32` (T = int) while its parameter carried the
// `double` — "Function return type does not match operand type of return
// inst! ret double %4" — so the two sides of the inference DISAGREED.
//
// THE FIX. Both pairings now run against the §22.5 binding: sema's own
// `bindArgsToParams` (the ONE binder body the overload-resolution phase-1
// inference and the §5.1 per-argument check already run) and, in codegen,
// the same lookup `buildOrderedArgs` already performs when it puts the
// arguments in parameter order. The two sides therefore infer the SAME T.
//
// ⚠ ORACLE DISCIPLINE. Every row asserts the program's STDOUT, not just its
// exit status: the defect prints a plausible-looking number (a pointer's low
// bits) where a `double` belongs, so an exit-status oracle cannot see it.
// The values are also run-to-run unstable (they read heap addresses), so the
// rows assert the exact expected text.
//
// ⚠ THE CONTROLS ARE NOT ROWS. The in-order named call, the explicit
// `<double>` call and the all-positional call are green on the base — they
// pin nothing as gtest rows (lane contract §7). They travel with this
// commit as conformance-corpus candidates under
// `/var/tmp/bezel-scratch/r44-m38-9328/probes/corpus-candidates/`.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The generic callee, in the shapes the rows below call it in. `Show<T>` is
// the issue's own repro (T is mentioned only by `x`); `Show3<T>` adds a
// DEFAULTED parameter (a parameter no argument binds contributes nothing,
// §14.5 *Inputs and phases*); `Show2<T>` declares the T-typed parameter
// SECOND, so the argument bound to it can be written FIRST.
//
// `x.ToString()` reads the parameter at the specialisation's T, which is
// exactly the read the wrong T corrupts.
const char* kCallee =
    "module M; "
    "public class G "
    "  public static method Show<T>(x: T, n: int): string "
    "    return x.ToString() + \"/\" + n.ToString(); "
    "  end Show; "
    "  public static method Show3<T>(x: T, n: int, m: int := 0): string "
    "    return x.ToString() + \"/\" + n.ToString() + \"/\" + m.ToString(); "
    "  end Show3; "
    "  public static method Show2<T>(n: int, x: T): string "
    "    return x.ToString() + \"/\" + n.ToString(); "
    "  end Show2; "
    "end G; "
    "public class Program ";

std::string program(const std::string& body) {
    // `body` is the whole `public static method Main(): int … end Main;`
    // member; only the enclosing class is still open here.
    return std::string(kCallee) + body + " end Program;";
}

} // namespace

// ---------------------------------------------------------------------------
// ROW 1 — the issue's own repro shape: TWO parameters, the T-typed one
// declared FIRST and the call's arguments REORDERED (`n` written before `x`).
//
// Pre-fix: T was inferred from the argument at the T-typed parameter's
// WRITTEN INDEX — the `n := 7` argument — so the body was monomorphized at
// T = int and printed the double's bits ("-1652957184/7" on the measured
// base). Post-fix: T = double and the row prints "2.5/7".
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_named_arg_generic_inference_9328,
           two_param_reordered_named_args_infer_t_from_the_named_formal) {
    auto r = runAot(program(
        "  public static method Main(): int "
        "    Console.WriteLine(G.Show(n := 7, x := 2.5)); "
        "    return 0; "
        "  end Main; "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2.5/7\n");
}

// ---------------------------------------------------------------------------
// ROW 2 — THREE parameters, the third DEFAULTED and omitted, the arguments
// reordered.
//
// The defaulted parameter binds no argument (§14.5 *Inputs and phases*: "an
// omitted optional parameter contributes nothing"), so the correspondence the
// inference runs against is the one the two remaining named arguments
// establish. Pre-fix the row printed "-1652826112/7/0"; post-fix it prints
// "2.5/7/0".
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_named_arg_generic_inference_9328,
           three_param_with_default_reordered) {
    auto r = runAot(program(
        "  public static method Main(): int "
        "    Console.WriteLine(G.Show3(n := 7, x := 2.5)); "
        "    return 0; "
        "  end Main; "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2.5/7/0\n");
}

// ---------------------------------------------------------------------------
// ROW 3 — the T-typed parameter declared SECOND, and the argument bound to
// it written FIRST.
//
// This is the mirror of row 1 and the discriminating shape: the positional
// pairing here unified the T-typed FORMAL with the argument at the other
// parameter's index, so T was inferred from `n := 7` (an `int`) and the
// `double` reached an `i32` parameter. Pre-fix the row printed a garbage
// number; post-fix it prints "2.5/7".
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_named_arg_generic_inference_9328,
           named_t_typed_argument_written_first) {
    auto r = runAot(program(
        "  public static method Main(): int "
        "    Console.WriteLine(G.Show2(x := 2.5, n := 7)); "
        "    return 0; "
        "  end Main; "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2.5/7\n");
}

// ---------------------------------------------------------------------------
// ROW 4 — a STRING T (a REFERENCE type, so the specialisation handles the
// runtime's refcounted string) under the ASan/LSan leg, loop-amplified 200×
// so a leak is decisive.
//
// The value assertion is the same wrong-T read as row 1 (the base printed
// "3953120/7" — a string pointer's bits read as an `int`); the ASan leg adds
// the OWNERSHIP half: at the CORRECT specialisation the callee receives a
// `string` and the caller's own reference is discharged exactly once, so a
// 200-iteration loop leaks nothing. A wrong fix that bound T to the wrong
// type would either strand the string's reference (a leak LSan reports) or
// release it twice (a double free ASan reports).
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_named_arg_generic_inference_9328,
           string_t_reordered_asan_leg_no_leak) {
    auto r = runAotChecked(program(
        "  public static method Main(): int "
        "    var s: string := \"hi\"; "
        "    var i: int := 0; "
        "    var acc: int := 0; "
        "    while i < 200 do "
        "      var line: string := G.Show(n := 7, x := s); "
        "      acc := acc + line.Length; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc.ToString()); "
        "    return 0; "
        "  end Main; "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 iterations of the 4-character text "hi/7".
    BEZEL_EXPECT_EQ(r.stdoutText, "800\n");
}
