// Sema — a §7.4-NARROWED READ used as an `if`-expression branch (§20) or as a
// `case`-expression arm (§19) is of its NON-NULLABLE type, so the join is
// non-nullable. Issue #6698 (RULED — reading 1 — at v0.361; confirmed three
// times: 2026-10-21, 2026-12-01).
//
// Spec: §7.4 (v0.361) *How narrowing is established*; §7.11 "The rule reads
// the operand's **static** type, so an operand that §7.4 has narrowed non-null
// is a non-nullable operand and the ordinary operator applies to it
// unchanged"; §12.7 *A narrowing converts nothing* — a narrowing "retypes the
// carrier and converts no value"; §22.6 "a read of a binding §7.4 has narrowed
// non-null is of its non-nullable type, as §7.11 reads it"; §20 "Both branches
// must have a common type"; §19 "**Expression-position type:** the construct's
// type is the left-fold of its arm-body types under the §20 common-type rule".
//
// THE DEFECT. §7.4's null-narrowing is a FLOW FACT and deliberately does NOT
// rewrite the carrier's published type (the nullable layout must stay visible
// to codegen), so the §20 join and the §19 fold read the DECLARED nullable
// type of a branch / arm: the common type of `string` and `string?` was
// `string?`, the join was nullable, and the error surfaced at the LATER use
// ("member access `.Length` on a nullable value requires narrowing it to
// non-null first", §7.4) — the ergonomics study's B8.
//
// THE ROWS. (1) the `if`-expression branch and (2) the `case`-expression arm
// — the two shapes the ruling names — now compile and print the right value.
// (3) the ruling's NEGATIVE CONTROL: a carrier that is NOT narrowed (assigned
// `null` on one path, which invalidates §7.4's narrowing) is still REJECTED —
// "a negative control in which `k` is not narrowed (for example, assigned
// `null` on one path first), which must still be rejected" (the ruling of
// 2026-10-21).

#include <string>

#include "support/aot_support.hpp"          // runAot — the AOT oracle
#include "support/aot_result_asserts.hpp"   // failedAtCompileTimeWithRealLocation
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

bool diagContains(const JitResult& r, const char* sub) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(sub) != std::string::npos) return true;
    return false;
}

// (1) The `if`-expression branch. `k` is narrowed non-null by its
// declaration's initializer (§7.4's assignment bullet: "from a declaration
// whose initializer is such an `expr`"), so the §20 branch is of the
// non-nullable `int`, the common type of `int` and `int` is `int`, and
// `const j: int := (if true then k else 7);` is well-typed. Prints 5.
//
// RED on the base: rejected — "the initializer for `j` is nullable but the
// target type is non-nullable (§7)".
const char* kIfExpressionBranch =
    "module M; public class Program "
    "  public static method Main() "
    "    var k: int? := 5; "
    "    const j: int := (if true then k else 7); "
    "    Console.WriteLine(j); "
    "  end Main; "
    "end Program;";

// (2) The `case`-expression arm (§19's left fold over the arm-body types).
// `n` is narrowed non-null by the `if n <> null` test, so the arm body `n` is
// of the non-nullable `int` and the fold's common type is `int`. Prints 3.
//
// RED on the base: rejected — "the argument to `Console.WriteLine` is
// nullable but the target type is non-nullable (§7)".
const char* kCaseExpressionArm =
    "module M; public class Program "
    "  public static method Main() "
    "    var n: int? := 3; "
    "    if n <> null then "
    "      var t := (case n of 3 => n, _ => 7); "
    "      Console.WriteLine(t); "
    "    end; "
    "  end Main; "
    "end Program;";

// (3) The ruling's NEGATIVE CONTROL. `k` is NOT narrowed here: the
// `k := null` on one path invalidates §7.4's narrowing (it is the second
// bullet of *How narrowing is invalidated*), so the §20 branch is of the
// DECLARED `int?` type and the `const j: int` store is still rejected.
//
// This row is GREEN on the base and MUST stay green: it is the control that
// says the fix narrows only a §7.4-narrowed read.
const char* kUnnarrowedBranch =
    "module M; public class Program "
    "  public static method Main() "
    "    var k: int? := 5; "
    "    if true then "
    "      k := null; "
    "    end; "
    "    const j: int := (if true then k else 7); "
    "    Console.WriteLine(j); "
    "  end Main; "
    "end Program;";

}  // namespace

// =====================================================================
// (1) An `if`-expression branch that is a §7.4-narrowed read is of its
// non-nullable type, so the §20 join is non-nullable (§7.11, §12.7, §22.6).
// =====================================================================
BEZEL_TEST(narrowed_nullable_read_if_expression_case_expression_common_type_6698,
           if_expression_branch_of_narrowed_read_is_non_nullable_spec_7_11) {
    JitResult r = runAot(kIfExpressionBranch);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n");
}

// =====================================================================
// (2) The same rule for a `case`-expression arm (§19's left fold).
// =====================================================================
BEZEL_TEST(narrowed_nullable_read_if_expression_case_expression_common_type_6698,
           case_expression_arm_of_narrowed_read_is_non_nullable_spec_19) {
    JitResult r = runAot(kCaseExpressionArm);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "3\n");
}

// =====================================================================
// (3) The ruling's negative control — a carrier that is NOT narrowed is
// still rejected (§7.4's invalidation; the 2026-10-21 ruling).
// =====================================================================
BEZEL_TEST(narrowed_nullable_read_if_expression_case_expression_common_type_6698,
           unnarrowed_branch_is_still_rejected_spec_7_4) {
    JitResult r = runAot(kUnnarrowedBranch);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagContains(r, "is nullable but the target type is non-nullable"));
}
