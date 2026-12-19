// fix #7056 (§14.1 *Generic types* / §2.5 *Type arguments* / §35.3 *Choice
// cases* / §35.4 *Choice classification*, v0.363): a generic CHOICE
// CONSTRUCTED inside a generic body produced a NOMINALLY DISTINCT LLVM type
// (`%"choice.Opt$spec0"`) where every surrounding site used the ERASED one
// (`%choice.Opt`), so the module failed LLVM's verifier and the compiler
// aborted with "codegen error: IR verification failed".
//
// THE DEFECT. §14.1 binds a generic type's declared parameters to the type
// ARGUMENTS at the use site; a generic METHOD's own (dead) template body has
// no arguments to bind, so every argument there is still UNBOUND and the whole
// template is emitted at the ERASED layout. Four sites decide that question —
// "does this instantiation specialize?" — and the house requires them to agree:
// `lowerTypeRef`'s generic-RECORD branch, `lowerTypeRef`'s generic-CHOICE
// branch and `lowerNew` all apply the #732 / #5242 `allUnbound` RULE ("a
// generic record/choice/class instantiation whose args are ALL unbound is laid
// out as the ERASED template struct"), reading the ONE predicate
// `isUnboundTemplateArg` (#3143: "so all three call this rather than
// open-coding the test").
//
// The FOURTH site — `RecordSubstGuard`, the substitution install the choice
// CONSTRUCTION path (`lowerCallDispatch`'s `ChoiceCaseSymbol` arm) uses — did
// NOT apply the rule: it installed `T := i32` (the erased placeholder) for an
// unbound argument, so `choiceStruct` minted a `%…$spec0` struct for the
// VALUE while the enclosing method's / lambda's declared `Opt<T>`, the
// case-expression PHI and the async task's result all used the ERASED
// `%choice.Opt`. Same layout, different nominal type → the module failed the
// verifier:
//
//   * "Function return type does not match operand type of return inst!" —
//     `ret %"choice.Opt$spec0"` against `%choice.Opt` (row 1: a lambda in a
//     generic method);
//   * "PHI node operands are not the same type as the result!" — a case
//     expression whose arms are generic-choice constructions (row 2).
//
// THE FIX. `RecordSubstGuard` applies the same `allUnbound` rule through the
// same `isUnboundTemplateArg` predicate, so with every argument unbound it
// installs NOTHING and the construction lowers at the ERASED layout — the one
// `lowerTypeRef` returns for the same type. With any BOUND argument nothing
// changes (the substitution is installed exactly as before), so a monomorphized
// body still specializes.
//
// ORACLE. `runAot` — the AOT family. Every row asserts the program's own
// stdout and exit code, so a silent zero-fill cannot pass.
//
// FAIL-WITHOUT. Both rows are RED on the base: the compiler aborts with
// "IR verification failed" before the program can run, so `ran == false` on
// both of them (the base emits exactly the two verifier messages quoted
// above).
//
// MEASURED on the base (r30-c1 @ 7e55e40d1), `bezelc -c`:
//   row 1  Function return type does not match operand type of return inst!
//          ret %"choice.Opt$spec0" %5  (function returns %choice.Opt)
//   row 2  PHI node operands are not the same type as the result!
//          %7 = phi %"choice.Opt$spec0" [ %10, %case.arm ],
//                                   [ { i32 1, { i32 } undef, { i8 } undef }, %case.arm4 ]
//
// The issue's FOURTH shape (the async `Task<Opt<T>>` one) does NOT reproduce
// on r30-c1: it compiles, runs and prints "16" (measured). It is therefore
// NOT a row here — a row that is green on the base pins nothing; it is a
// corpus candidate (see the handback).
//
// The issue's NESTED shape (`Opt<Opt<T>>.Some(Opt<T>.Some(x))`) has a
// SECOND root cause, outside this fix's reach: the choice construction's
// PAYLOAD ARGUMENTS are lowered while the construction's own substitution is
// still active, so a nested construction of the SAME choice sees the outer
// construction's parameter binding. That one needs the scope fix in
// `lowerCallDispatch` (a function another lane owns) and is reported in the
// lane's handback.

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

// ── Row 1 — a LAMBDA in a generic method returning a generic choice. The
// lambda's declared return type (`Opt<T>`) is the ERASED `%choice.Opt`; the
// body's construction was the specialized `%choice.Opt$spec0`.
//
// §14.1: a generic method's body is emitted once per instantiation, and its
// own template body is the erased one. The VALUE the lambda returns must have
// the same nominal type as the lambda's declared return type.
BEZEL_TEST(codegen_generic_choice_construction_in_generic_body_7056,
           lambda_in_generic_method_returns_generic_choice_spec_14_1) {
    auto r = runAot(
        "module Smsg5; "
        "public choice Opt<T> Some(v: T), No; end Opt; "
        "public class Api "
        "  public static method L<T>(x: T): Opt<T> "
        "    var f := lambda(y: T): Opt<T> => Opt<T>.Some(y); "
        "    return f(x); "
        "  end L; "
        "end Api; "
        "public class Program "
        "  public static method Main() "
        "    Console.WriteLine((case Api.L<int>(11) of "
        "      Some(var v) => $\"{v}\", No => \"no\")); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("11\n"));
}

// ── Row 2 — a CASE EXPRESSION whose arms are generic-choice constructions.
// The scrutinee and the payload-bearing arm were `%choice.Opt$spec0`; the
// payload-FREE arm (`Opt<T>.No`, which is lowered by `choiceCaseConstant`
// through `lowerTypeRef`) was the ERASED `%choice.Opt` — so the join's PHI
// mixed two nominal types.
//
// §17: every arm of a case expression yields the same type, so the join is
// one PHI over that type.
BEZEL_TEST(codegen_generic_choice_construction_in_generic_body_7056,
           case_expression_over_generic_choice_arms_spec_17) {
    auto r = runAot(
        "module Smsg11; "
        "public choice Opt<T> Some(v: T), No; end Opt; "
        "public class Api "
        "  public static method C<T>(x: T, b: bool): Opt<T> "
        "    if b then return Opt<T>.Some(x); end; "
        "    return Opt<T>.No; "
        "  end C; "
        "  public static method K<T>(x: T): Opt<T> => (case Opt<T>.Some(x) of "
        "    Some(var v) => Opt<T>.Some(v), No => Opt<T>.No); "
        "end Api; "
        "public class Program "
        "  public static method Main() "
        "    Console.WriteLine((case Api.C<int>(17, true) of "
        "      Some(var v) => $\"{v}\", No => \"no\")); "
        "    Console.WriteLine((case Api.C<int>(17, false) of "
        "      Some(var v) => $\"{v}\", No => \"no\")); "
        "    Console.WriteLine((case Api.K<int>(18) of "
        "      Some(var v) => $\"{v}\", No => \"no\")); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("17\nno\n18\n"));
}
