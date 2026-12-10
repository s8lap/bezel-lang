// Sema — §14.2 case 2 / §14.5 phase 1 / §22.6 / #10449: an INFERRED type
// argument at an interface/class/`IComparable<T>` bound is checked, and a
// nullable one is refused.
//
// THE RULE.
//
// §14.2 (v0.361), case 2: "a nullable type argument does not satisfy an
// interface or class type bound" — and a type bound (naming a class or an
// interface) "implies non-null T". A nullable type argument therefore
// satisfies NO type bound.
//
// §14.5 (v0.361), phase 1: "a parameter type that is a bare type parameter X
// binds X to the argument's static type". An INFERRED type argument is a type
// argument like any other, so §14.2's rule reaches it: the bound check runs
// on the inferred substitution, exactly as for a written type-argument list.
//
// §22.6 (v0.361): "The argument's static type is its type at the call: a read
// of a binding §7.4 has narrowed non-null is of its non-nullable type." So a
// NARROWED argument binds a NON-nullable type argument, which satisfies the
// bound — that is the one case the rule admits, and it is what keeps
// `if n <> null then Q(n)` working.
//
// THE DEFECT (#10449, MEASURED on the base `r30-c1` and on the stack alike).
// The call-site §14.2 check read the rule for EXPLICIT type arguments only —
// `checkMethodGenericConstraints(subst, /*inferred=*/true)` skipped the
// nullable-bound arm — so an inferred type argument was never checked against
// the callee's bounds:
//
//     H.Cmp(n)      with n: int?   COMPILED
//     H.Cmp<int?>(n)                 refused (§14.2)
//
// A user-interface bound and a user-class bound behaved the same way. The
// report's own example uses a `var n: int? := 3` LOCAL: that declaration is
// §7.4-narrowed (the initializer is not null), so the read is of its
// non-nullable type (§22.6) and the call is ADMITTED — by the narrowing, not
// by a hole. The defect's true shape is the UN-narrowed nullable, the one
// this file's row 2 pins.
//
// ORACLE. Row 1 is the report's own example: the program COMPILES, RUNS and
// prints the callee's value (§7.4's declaration narrowing). Row 2 is the same
// call with an UN-narrowed nullable argument: the program is refused at
// compile time with §14.2's own diagnostic, so it never runs — there is no
// stdout, no exit code and no allocation to leak (the neighbouring §14.2
// rejection rows, #10107's, assert the same way).
//
// Cite: spec §14.2 case 2, §14.5 phase 1, §22.6, §7.4, v0.361.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The house §14.2 constraint diagnostic, spelled once.
constexpr const char* kConstraintViolation =
    "does not satisfy the constraint `where T: IComparable<T>` (\xC2\xA7" "14.2)";

// The callee under test: `H.Cmp<T>(x: T) where T: IComparable<T>`.
constexpr const char* kCallee =
    "module M; "
    "public class H "
    "  public static method Cmp<T>(x: T): int where T: IComparable<T> "
    "    return 1; "
    "  end Cmp; "
    "end H; ";

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 — THE REPORT'S OWN EXAMPLE: a §7.4-narrowed local.
//
// `var n: int? := 3` is narrowed at its declaration (§7.4 "the declaration's
// assignment"), so the read `n` is of its non-nullable type (§22.6) and binds
// a non-nullable type argument — which satisfies §14.2's `IComparable<T>`
// bound. The call is admitted, and the program runs.
//
// This row is the CONTROL that keeps the narrowing honest: a fix that refuses
// every inferred nullable at a type bound (reading the substitution's carried
// nullability instead of the §7.4 facts) refuses this program too.
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_type_bound_nullable_arg_10449,
           the_report_example_is_a_narrowed_read_and_stays_admitted) {
    auto r = runAot(std::string(kCallee) +
                    "public class Program "
                    "  public static method Main() "
                    "    var n: int? := 3; "
                    "    Console.WriteLine(H.Cmp(n)); "
                    "  end Main; "
                    "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// ---------------------------------------------------------------------------
// Row 2 — THE DEFECT'S TRUE SHAPE: the same call with an UN-narrowed
// nullable argument.
//
// The argument is a PARAMETER, so nothing narrows it: its static type is
// `int?`, the binding is `int?`, and §14.2 case 2 refuses it — with the
// constraint's own diagnostic, the same one an explicit `H.Cmp<int?>(n)`
// draws.
//
// Before the fix the program COMPILED (and the callee, specialised at the
// non-nullable `int`, was handed the null).
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_type_bound_nullable_arg_10449,
           an_un_narrowed_nullable_argument_is_refused_at_the_bound) {
    auto r = runAot(std::string(kCallee) +
                    "public class Program "
                    "  public static method Run(n: int?) "
                    "    Console.WriteLine(H.Cmp(n)); "
                    "  end Run; "
                    "  public static method Main() "
                    "    Run(3); "
                    "    Run(null); "
                    "  end Main; "
                    "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `int?` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolation));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}
