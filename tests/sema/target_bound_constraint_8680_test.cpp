// Spec-derived regression test for issue #8680
// (spec §14.5 phase 3 + §14.2, v0.361).
//
// THE DEFECT. A method type parameter that is bound ONLY from the call's
// TARGET type (§14.5 phase 3, *Target-typed completion*) was never checked
// against its `where` clause. §14.5: "§14.2 constraint satisfaction is
// checked after inference completes, on the full substitution, exactly as for
// a written type-argument list", and phase 3: "A type parameter still
// unbound is bound from the call's **target type**, where the call site has
// one". The target-bound parameter IS part of that full substitution, so the
// `where` clause is checked on it.
//
// MEASURED (pre-fix, r30-c1 = db69d8c9d): `var r: Box? := Q.Mk();` over
// `Mk<K>(): owned K? where K: IComparable<K>` binds `K` := Box, and `Box`
// is not `IComparable<Box>` — yet the call compiled, ran and printed `True`.
// The SAME call spelled `Q.Mk<Box>()` was rejected ("type argument `Box`
// does not satisfy the constraint `where K: IComparable` (§14.2)"), and so
// was the argument-bound spelling (`Q.Mk(b)` with `b: Box`). Only the
// target-bound spelling slipped through.
//
// The FIX. The §14.2 constraint check at a generic method's call site is now
// a routine of its own (`ExprTC::checkGenericMethodConstraints`), and the
// §14.5 phase-3 completion path runs it on the FULL substitution — the
// target-bound parameter together with the ones the arguments bound — with
// the SAME diagnostic the explicit and argument-bound paths produce.
//
// The rows below are on the AOT oracle (the real driver), not the deprecated
// in-process JIT harness.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The issue's own repro, VERBATIM.
const char kTargetOnlyConstraint[] = R"(
module P;
public class Box
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Box;
public static class Q
  public static method Mk<K>(): owned K? where K: IComparable<K>
    return null;
  end Mk;
end Q;
public class Program
  public static method Main()
    var r: Box? := Q.Mk();
    Console.WriteLine(r = null);
  end Main;
end Program;
)";

// The issue's p22 shape: the null-lambda completion path (#8626) binds `K`
// from the TARGET, and the `where` clause was not checked on it either.
const char kNullLambdaTargetBinding[] = R"(
module P;
public class Box
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Box;
public static class Q
  public static method F<T, K>(xs: Array<T>, key: (T) -> K?): K? where K: IComparable<K>
    return null;
  end F;
end Q;
public class Program
  public static method Main()
    var xs: Array<int> := [1, 2, 3];
    var r: Box? := Q.F(xs, lambda(v) => null);
    Console.WriteLine(r = null);
  end Main;
end Program;
)";

// The ADMITTING TWIN of the issue's repro: the target binds `K` := Cmp, and
// `Cmp` IS `IComparable<Cmp>`, so the `where` clause is satisfied on the
// full substitution. This row is the fix's POSITIVE direction — it must stay
// admitted (it is admitted on the base too, so on its own it pins nothing;
// it is here as the suite's leak-loop boundary control, which a corpus case
// cannot express).
const char kTargetBoundConformingType[] = R"(
module P;
public class Cmp: IComparable<Cmp>
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
  public method CompareTo(other: Cmp): int
    return 0;
  end CompareTo;
end Cmp;
public static class Q
  public static method Mk<K>(): owned K? where K: IComparable<K>
    return null;
  end Mk;
end Q;
public class Program
  public static method Main()
    var n := 0;
    for var i in 0..<200 do
      var c := new Cmp("x");
      var r: Cmp? := Q.Mk();
      if r = null then n := n + 1; end if;
      n := n + c.Name.Length - 1;
    end for;
    Console.WriteLine(n);
  end Main;
end Program;
)";

// The §14.2 rejection the target-bound call must now produce — the SAME
// wording the explicit spelling produces ("type argument `Box` does not
// satisfy the constraint `where K: IComparable` (§14.2)").
bool hasConstraintRejection(const JitResult& r) {
    return diagnosticMessageContains(
               r, "does not satisfy the constraint `where K: IComparable<K>`") &&
           diagnosticMessageContains(r, "(§14.2)");
}

}  // namespace

// ===========================================================================
// REJECT tests — these FAIL without the fix, PASS with it
// ===========================================================================

// The issue's own repro. Before the fix the call compiled, ran and printed
// `True`; with the fix it is rejected with the §14.2 constraint diagnostic —
// the same one the explicit spelling `Q.Mk<Box>()` produces.
BEZEL_TEST(target_bound_constraint_8680,
           target_bound_type_argument_violates_where_clause_rejected_spec_14_5_14_2) {
    auto r = runAot(kTargetOnlyConstraint);
    BEZEL_EXPECT_TRUE(hasConstraintRejection(r));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// The issue's p22 shape: the null-lambda completion path binds `K` from the
// TARGET, so the `where` clause must be checked on it too.
BEZEL_TEST(target_bound_constraint_8680,
           null_lambda_target_bound_type_argument_violates_where_clause_rejected_spec_14_5_14_2) {
    auto r = runAot(kNullLambdaTargetBinding);
    BEZEL_EXPECT_TRUE(hasConstraintRejection(r));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ===========================================================================
// BOUNDARY CONTROL — admitted on the base too; it pins the fix's POSITIVE
// direction (a fix that over-rejected the target-bound call would make it
// red) and it carries the leak loop a corpus case cannot express.
// ===========================================================================

BEZEL_TEST(target_bound_constraint_8680,
           target_bound_conforming_type_argument_still_admitted_spec_14_5_14_2) {
    auto r = runAotChecked(kTargetBoundConformingType);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
