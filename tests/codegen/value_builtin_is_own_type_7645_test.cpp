// Regression tests for issue #7645 — `g is Guid` over a non-null `Guid?`
// evaluates FALSE, where §12.7 says a type test against the operand's own
// underlying type is TRUE for a non-null carrier.
//
// THE ISSUE'S OWN REPRO (v0.361, §12.7 / §7.4):
//
//     var g: Guid? := Guid.Parse("11111111-2222-3333-4444-555555555555");
//     if g is Guid then
//       Console.WriteLine("yes");        // "no"  (must be "yes")
//     else
//       Console.WriteLine("no");
//     end;
//
// MEASURED by the R37 C2-09 reviewer (v0.350) and re-measured on the base
// (`r30-c1`, a58e4fade): the program printed "no".
//
// THE DEFECT. §12.7: "A **nullable target** tests as its underlying type:
// `x is T?` has the answer of `x is T` and narrows as it does — `false` at
// `null`" and "A test naming the operand's own type is admitted: statically
// true (for `as`, the value wrapped as `T?`), or, over the nullable form, the
// null test." So `g is Guid` over a `Guid?` is the NULL TEST: true for a
// non-null carrier.
//
// The answer is decided STATICALLY (`lowerTypeTest`, src/codegen/
// LlvmBackend_Layout.cpp) on the identity of the carrier's underlying type
// with the tested type, and that identity is `staticTypeIdentical`
// (src/codegen/LlvmBackend_impl.hpp) — which compares two Named type refs by
// their `declaration`. A value-builtin written as an ANNOTATION resolves to
// a DECLARATION-LESS Named ref (the head name "Guid", `declaration ==
// nullptr` — the same shape a bare type PARAMETER takes), so the two
// spellings of ONE type compared UNEQUAL:
//
//   * the nullable-value arm's `typesMatch` was false → the answer was
//     `false` — the issue's repro;
//   * the concrete-value arm could not even be REACHED for such an operand
//     (`concreteValueTypeOperand` requires a `declaration` for a Named ref),
//     so `g is Guid` over a NON-nullable `Guid` was DROPPED and read as
//     `false` — the same answer, one arm further down.
//
// THE FIX. Compare the two by the value-builtin NAME they denote:
// `valueBuiltinName` resolves that name across all THREE shapes a
// value-builtin takes (the builtinClassSym declaration, the
// declaration-less annotation and the imported form) and IGNORING
// nullability (§12.7: "a nullable target tests as its underlying type").
// Every other shape is still decided by `staticTypeIdentical`, unchanged.
//
// ORACLE. `runAot` — the AOT oracle (never the deprecated in-process JIT
// harness), the oracle the neighbouring value-builtin type-test rows use
// (tests/codegen/is_narrow_value_builtin_3122_test.cpp). The defect is a
// wrong BOOLEAN, not a memory error, so the plain AOT path decides it
// DETERMINISTICALLY: the base answers `false` on every run. Every row
// asserts the program's own stdout AND its exit code.
//
// Cite: spec §12.7 (type tests `is` / `is not` / `as`), §7.2 (nullable
// value types), §7.4 (member access on a nullable value), §17.4 (`as` on
// value types), stdlib §2.5–§2.6 (`DateTime` / `Guid`), v0.361. Related:
// #3122 (the value-builtin narrowing half), #8593 (the nullable-target half).

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAot
#include "support/codegen_support.hpp"      // JitResult
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;

namespace {

// The program ran to completion: it compiled, the toolchain was NOT skipped
// (a skip must fail the row, not pass it silently), it exited normally with
// the program's own exit code, and it printed EXACTLY the expected output.
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
//
// §12.7 (v0.361): a test naming the operand's own type is admitted —
// "statically true … or, over the nullable form, the null test" — so a
// non-null `Guid?` carrier answers `true`.
//
// FAIL-WITHOUT (base `r30-c1`, a58e4fade): "no".
//
// PASS-WITH: "yes".
BEZEL_TEST(value_builtin_is_own_type_7645,
           issue_repro_guid_nullable_is_guid_spec_12_7) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var g: Guid? := Guid.Parse("11111111-2222-3333-4444-555555555555");
    if g is Guid then
      Console.WriteLine("yes");
    else
      Console.WriteLine("no");
    end;
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "yes\n");
}

// ── The NULLABLE TARGET ─────────────────────────────────────────────────────
//
// §12.7 (v0.361): "A **nullable target** tests as its underlying type:
// `x is T?` has the answer of `x is T`" — so `g is Guid?` has the answer of
// `g is Guid`.
//
// FAIL-WITHOUT (base `r30-c1`, a58e4fade): "no".
//
// PASS-WITH: "yes".
BEZEL_TEST(value_builtin_is_own_type_7645,
           guid_nullable_is_guid_nullable_target_spec_12_7) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var g: Guid? := Guid.Parse("11111111-2222-3333-4444-555555555555");
    if g is Guid? then
      Console.WriteLine("yes");
    else
      Console.WriteLine("no");
    end;
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "yes\n");
}

// ── The NON-NULLABLE carrier — the same root cause, one arm further down ────
//
// §12.7 (v0.361): "A test naming the operand's own type is admitted:
// statically true" — over a non-nullable `Guid` there is no null test to
// make, so the answer is statically `true`. Before the fix the test was
// DROPPED (the concrete-value arm's gate requires a `declaration`, which an
// annotated value-builtin does not have) and read as `false`.
//
// FAIL-WITHOUT (base `r30-c1`, a58e4fade): "no".
//
// PASS-WITH: "yes".
BEZEL_TEST(value_builtin_is_own_type_7645,
           guid_non_nullable_is_guid_spec_12_7) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var g: Guid := Guid.Parse("11111111-2222-3333-4444-555555555555");
    if g is Guid then
      Console.WriteLine("yes");
    else
      Console.WriteLine("no");
    end;
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "yes\n");
}

// ── The other member of the value-builtin family ─────────────────────────────
//
// `DateTime` (stdlib §2.5) is the same shape — a value-builtin written as an
// ANNOTATION — so it took the same answer.
//
// FAIL-WITHOUT (base `r30-c1`, a58e4fade): "no".
//
// PASS-WITH: "yes".
BEZEL_TEST(value_builtin_is_own_type_7645,
           datetime_nullable_is_datetime_spec_12_7) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var d: DateTime? := new DateTime(2024, 6, 15);
    if d is DateTime then
      Console.WriteLine("yes");
    else
      Console.WriteLine("no");
    end;
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "yes\n");
}

// ── The `as` SPELLING of the same relation ───────────────────────────────────
//
// §17.4 (v0.361): "`x as T` produces `T?`" — a wrapped copy on a compatible
// unbox, `null` otherwise — and over the operand's OWN type the copy is the
// operand itself, so a non-null `Guid?` stays non-null. The base could not
// see that the operand's type and the target's type are ONE type (the
// declaration-less identity hole), so it answered `null`.
//
// FAIL-WITHOUT (base `r30-c1`, a58e4fade): "False".
//
// PASS-WITH: "True".
BEZEL_TEST(value_builtin_is_own_type_7645,
           guid_nullable_as_guid_spec_17_4) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var g: Guid? := Guid.Parse("11111111-2222-3333-4444-555555555555");
    var h: Guid? := g as Guid;
    Console.WriteLine(h <> null);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "True\n");
}
