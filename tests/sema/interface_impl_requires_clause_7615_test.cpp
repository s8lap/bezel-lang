// fix #7615 (§22.16 rule 3, v0.361): an INTERFACE IMPLEMENTATION may not
// declare `requires` clauses.
//
// Spec citation, verbatim (§22.16 "Inheritance, interfaces, and dispatch"
// rule 3, v0.361): "**An override or implementation may not declare
// `requires` clauses.** Strengthening a precondition breaks every caller
// dispatching through the base contract, and no weakening syntax exists in
// this revision: the override's effective precondition is the inherited one,
// verbatim."
//
// The OVERRIDE half of that rule was enforced (the diagnostic at
// `TypeResolution_Checks.cpp`'s override-validation site — pinned by
// `tests/codegen/contract_clauses_override_inherit_requires_3611_test.cpp`);
// the IMPLEMENTATION half had NO site, so the issue's repro compiled clean:
//
//   module M;
//   public interface IHalf
//     method Half(x: int): int;
//   end IHalf;
//   public class C : IHalf
//     public method Half(x: int): int
//       requires(x > 5)          <-- §22.16 rule 3 forbids this
//       return x / 2;
//     end Half;
//   end C;
//
// MEASURED on the base (r30-c1): `bezelc` accepted the program (exit 0, no
// diagnostic). With the fix: one error at the clause's own location, naming
// the implemented member and the §22.16 rule.
//
// The row is the issue's literal repro, so it is RED without the fix (the
// base compiles the program, `r.ran` is true and no diagnostic is present)
// and GREEN with it.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

BEZEL_TEST(sema_interface_impl_requires_clause_7615,
           implementation_declaring_requires_is_rejected_spec_22_16) {
    auto r = runAot(R"bzl(module M;
public interface IHalf
  method Half(x: int): int;
end IHalf;
public class C : IHalf
  public method Half(x: int): int
    requires(x > 5)
    return x / 2;
  end Half;
end C;
public class App
  public static method Main(): int => 0;
end App;
)bzl");
    // The program must NOT compile: the §22.16 rule-3 violation is an error,
    // not a warning, and the compile must fail (never a runtime failure).
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // The diagnostic names the implemented member and cites §22.16 — the
    // exact text, so a future regression that reports something else (or
    // reports nothing) is caught.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "implementation of `Half` may not declare a `requires` clause"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "\xC2\xA7""22.16"));
}
