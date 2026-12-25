// fix #11430 (§14.2 / §17.11 / §16.4, v0.377): the `where T: new()`
// constraint's VALUE arm admitted substitutions that are NOT defaultable,
// so the generic body's `new T()` produced a value the language has no zero
// for.
//
// THE RULE. §14.2 (v0.377), the value arm of the `new()` row, QUOTED: "A
// value-type substitution satisfies the constraint exactly when it is
// defaultable (§17.11), and `new T()` for it is equivalent to
// `default(T)`."
//
// §17.11 (v0.377), QUOTED: "The types for which `default(T)` is defined are
// exactly the defaultable types — a derived type property (§3.6): every
// nullable type `T?`, and every non-nullable value type whose components
// are recursively defaultable." Its "Not defaultable" list names, among
// others, "`Range<T>` (§16.3), whose all-zero value would have the zero step
// §16.4 excludes" and "any record or inline array with a non-defaultable
// component".
//
// THE DEFECT (measured on the base, issue #11430).
//
//   * `G<Range<int>>()` — `Range<int>` is a value type (stdlib §9.8: "a
//     compiler-intrinsic record") that is NOT defaultable (§17.11), so the
//     value arm refuses it. The base ADMITTED it: the constraint check
//     answered the question from the NULLABLE form's defaultability (the
//     `Range<int>?` row is admitted, and correctly so), while the lowering
//     of `new T()` at the same substitution built the `Range`'s own layout
//     — a `{ i64, i64, i64, i8 }` struct — and returned it through a
//     pointer, which is not what the function's `owned T` return expects.
//     The COMPILER then aborted:
//
//         Function return type does not match operand type of return inst!
//           ret ptr %0
//          %bz.range = type { i64, i64, i64, i8 }
//         bezelc: codegen error: IR verification failed
//
//     A program §14.2 refuses must get the §14.2 diagnostic, not a
//     compiler crash.
//   * `G<[3]R2>()` — an inline array whose ELEMENT type is not defaultable
//     (`R2` is a record with a `string` field; §17.11: "an inline array
//     whose element type is not defaultable"). The base ADMITTED it, and
//     the generic body's `new T()` there degraded to a zero value.
//
// THE FIX. The value arm of `sema::typeSatisfiesNewConstraint`
// (src/sema/TypeResolution_Checks.cpp) now asks the DEFAULTABILITY
// AUTHORITY — `sema::typeHasNoDefault`, the same authority the `default(T)`
// operator itself reads (`ExprTC::defaultIllFormed` forwards to it) — so the
// two halves of §14.2's rule cannot disagree. The VALUE/REFERENCE half of
// the question is read through `sema::newConstraintValueKind`, the house's
// own discriminator (the standard library's value RECORDS through
// `sema::isBuiltinValueTypeRef`; a user type through its declaration's own
// kind) — the SAME discriminator the NULLABILITY half of the same row reads
// (`sema::newConstraintNullability`, the #11366 round-3 fix).
//
// These rows are the ISSUE's own repro and its sibling. Each is RED on the
// base and GREEN with the fix.
//
// The admitting twins — `G<int>()`, `G<int?>()`, `G<Range<int>?>()` (the
// nullable form, which IS defaultable), `G<Point>()` over a record of
// numbers, `G<[3]int>()` — are NOT gtest rows: they are green on the base,
// so they pin nothing. They are filed as corpus candidates with their spec
// sentences under the lane's probe directory (`corpus-candidates/`, lane
// contract §7).

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation, diagnosticMessageContains
#include "support/aot_support.hpp"         // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The issue's own generic factory: its body constructs its type parameter —
// the shape §14.2's `new()` row is about. The type argument is the
// SUBSTITUTION the constraint is read at.
const char* kG =
    "public class Program "
    "  public static method G<T>(): owned T where T: new() "
    "    return new T(); "
    "  end G; ";

// The record whose `string` field makes it non-defaultable (§17.11) — the
// element type of the inline-array row below.
const char* kR2 = "public record R2(S: string) end R2; ";

// Asserts a clean, real-location §14.2 refusal at the substitution site.
void expectNewConstraintRejected(const std::string& program) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "does not satisfy the constraint"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "new()"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "\xC2\xA7" "14.2"));
}

}  // namespace

// =====================================================================
// fix #11430 / §14.2 / §17.11 / §16.4 — a `Range<T>` substitution is not
// defaultable, so the value arm refuses it (and the COMPILER no longer
// aborts on the malformed IR the admitted substitution produced)
// =====================================================================

// The issue's own repro: `G<Range<int>>()`.
//
// RED without the fix: the base COMPILED the program and the compiler then
// ABORTED in codegen — "Function return type does not match operand type of
// return inst!" / "bezelc: codegen error: IR verification failed (malformed
// IR emitted; see report above)". The program is well-formed; the fault is
// the compiler's own lowering of `new T()` at a substitution §14.2 refuses.
BEZEL_TEST(where_new_constraint_value_defaultable_11430,
           where_new_rejects_range_substitution_spec_14_2_17_11) {
    expectNewConstraintRejected(
        std::string("module M; import System; ") + kG +
        "  public static method Main(): int "
        "    using var v := G<Range<int>>(); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
}

// =====================================================================
// fix #11430 / §14.2 / §17.11 / §15.1 — an inline array whose ELEMENT
// type is not defaultable is not defaultable either
// =====================================================================

// §17.11: an inline array is defaultable only where its element type is
// ("an inline array whose element type is not defaultable" is on the "Not
// defaultable" list), and §14.2's value arm requires defaultability. `R2`
// declares a `string` field — a non-nullable reference type, §17.11 — so
// `R2` is not defaultable and neither is `[3]R2`.
//
// RED without the fix: the base ADMITTED the substitution (the inline array
// had no arm at all — §15.1 makes it a value type, so §14.2's value arm
// reaches it), and the generic body's `new T()` there degraded to a zero
// value.
BEZEL_TEST(where_new_constraint_value_defaultable_11430,
           where_new_rejects_inline_array_of_non_defaultable_element_spec_14_2_17_11) {
    expectNewConstraintRejected(
        std::string("module M; import System; ") + kR2 + kG +
        "  public static method Main(): int "
        "    using var v := G<[3]R2>(); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
}
