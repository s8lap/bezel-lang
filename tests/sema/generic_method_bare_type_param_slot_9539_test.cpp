// fix #9539 (§28.3 *Bare-type-parameter returns* / *Calls mint* clause 7,
// v0.360):
//
//   "A slot whose declared return is a bare type parameter is therefore never
//    mint-announcing at any instantiation: the lambda takes *Bare-type-
//    parameter returns*' callee-side admission — a capture- or plain-
//    parameter-sourced borrow is admitted, a fresh frame is an owned
//    production, rejected at the return path."
//
//   …and §28.3 *Bare-type-parameter returns*' CALLEE side, clause 2: "At class
//   and interface substitutions, with a non-empty potential source set, every
//   return path must supply `null` or a borrow whose sources outlive the
//   call"; clause 4: "A fresh owned value … is rejected at the return site".
//   The admission is enforced PER INSTANTIATION CATEGORY (§3.6 rule 2): at a
//   value substitution it is vacuous, at a class substitution the fresh owned
//   value is rejected.
//
// WHAT THE DEFECT WAS (measured on r30-c1 @ 577ecfcba).
//
//   A generic method that returns a BARE type parameter and whose return path
//   calls a FUNCTION-VALUE parameter admitted a callback that MINTS a fresh
//   CLASS. The fresh instance had no owner and leaked:
//
//     module T;
//     public class Box
//       private _v: int;
//       public constructor(v: int) _v := v; end constructor;
//       public method V(): int => _v;
//     end Box;
//     public class Program
//       static method Apply<T>(f: () -> T): T => f();
//       public static method Main(args: Array<string>): int
//         Console.WriteLine(Apply(lambda() => new Box(3)).V());
//         return 0;
//       end;
//     end;
//
//   printed `3` and leaked (`SUMMARY: AddressSanitizer: 16 byte(s) leaked in
//   1 allocation(s).`, exit 1) — the `Box` was allocated inside the lambda
//   and never disposed.
//
//   The CONCRETE twin — `static method Apply(f: () -> Box): Box => f();` — was
//   REJECTED at compile time, twice: the §28.3 producer-row callee-side
//   lambda check ("a lambda body's return path produces a fresh owned value
//   (`Box`) at a target slot whose declared return type is `Box`") and the
//   declaration-site static-return check. The generic CLASS twin —
//   `Holder<Box>.Take(f: () -> T): T` — was rejected with the FIRST of those
//   two, the same text.
//
//   The discriminator: the producer-row callee-side admission reads the target
//   slot's DECLARED, PRE-SUBSTITUTION return type, and a generic METHOD's
//   formal `f: () -> T` names the METHOD's own type parameter — the
//   method-level type-argument substitution was never applied to that slot
//   before the check, so a bare `T` was not a "concrete class/interface slot"
//   and the check was a no-op. The generic CLASS twin did not escape because
//   the class-level substitution IS applied to the slot at the lambda visit.
//
// WHAT THE FIX DOES (sema, at the call site — NOT in codegen).
//
//   The method-level type-argument substitution (the explicit `<…>` list, else
//   the argument-inferred one) is applied to a bare type-parameter slot before
//   the §28.3 producer-row callee-side admission, so the very same rule, the
//   very same diagnostic text and the very same diagnostic site as the
//   concrete twin's rejection fires at the CLASS substitution. At a VALUE
//   substitution the admission is spec-vacuous and nothing is rejected.
//
//   The rows below pin the REJECTIONS. The admitting twins (the same shape
//   with a legal value: a `string` body, an `int` body, a capture-sourced
//   borrow, a `null` body, an `owned`-marked slot) are green on the base and
//   on this tip and are handed to the corpus through the lane's
//   `corpus-candidates/` directory.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

// The §28.3 producer-row callee-side rejection, verbatim. The slot's DECLARED
// return type reads `Box` — the SUBSTITUTED type of the bare `T`.
#define PRODUCER_ROW_MSG                                                      \
    "a lambda body's return path produces a fresh owned value (`Box`) at a "  \
    "target slot whose declared return type is `Box`"

// The class the fresh frame is minted at.
static const char kBoxClass[] =
    "public class Box\n"
    "  private _v: int;\n"
    "  public constructor(v: int) _v := v; end constructor;\n"
    "  public method V(): int => _v;\n"
    "end Box;\n";

// The generic method under test: a BARE type-parameter return whose return
// path calls a FUNCTION-VALUE parameter.
static const char kApplyGeneric[] =
    "  static method Apply<T>(f: () -> T): T => f();\n";

// REJECT (§28.3 *Bare-type-parameter returns* callee side clause 2 + clause 4,
// §28.3 *Calls mint* clause 7, v0.360): the INFERRED instantiation.
//
//   `Apply(lambda() => new Box(3))` infers `T = Box` — a CLASS substitution —
//   so the bare `T` slot is the concrete class slot the producer row reads,
//   and the fresh `Box` minted in the lambda's return path is the fresh owned
//   value that row rejects. Before the fix the program compiled and leaked
//   16 B in 1 allocation.
//
//   The diagnostic site is the lambda's return path: line 10, column 41 (the
//   `new Box(3)` expression).
//
//   The count assertion pins "one program, one diagnostic": the producer-row
//   rule can be reached twice for the same lambda (the lambda visit and the
//   call site that applies the method-level substitution), and a program that
//   reported the same rejection twice would be a new defect.
BEZEL_TEST(generic_method_bare_type_param_slot_9539,
           inferred_class_substitution_rejects_fresh_mint_spec_28_3) {
    auto r = runAot(
        "module T;\n" + std::string(kBoxClass) +
        "public class Program\n" + kApplyGeneric +
        "  public static method Main(args: Array<string>): int\n"
        "    Console.WriteLine(Apply(lambda() => new Box(3)).V());\n"
        "    return 0;\n"
        "  end;\n"
        "end;\n");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, ":10:41: " PRODUCER_ROW_MSG));
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, PRODUCER_ROW_MSG), 1);
}

// REJECT (the same rule, the same site): the EXPLICIT instantiation.
//
//   `Apply<Box>(lambda() => new Box(3))` names the class substitution
//   outright, so the bare `T` slot is a class slot before the lambda is even
//   visited. Before the fix this program compiled and leaked 16 B in 1
//   allocation as well.
//
//   The diagnostic site is the lambda's return path: line 10, column 46 (the
//   `new Box(3)` expression).
BEZEL_TEST(generic_method_bare_type_param_slot_9539,
           explicit_class_substitution_rejects_fresh_mint_spec_28_3) {
    auto r = runAot(
        "module T;\n" + std::string(kBoxClass) +
        "public class Program\n" + kApplyGeneric +
        "  public static method Main(args: Array<string>): int\n"
        "    Console.WriteLine(Apply<Box>(lambda() => new Box(3)).V());\n"
        "    return 0;\n"
        "  end;\n"
        "end;\n");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, ":10:46: " PRODUCER_ROW_MSG));
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, PRODUCER_ROW_MSG), 1);
}
