// Spec-derived regression tests for issue #9493: spec §14.2 rule 7 (v0.360)
// "T is a choice (§35) that lists I ... and declares the matching public
// members (§35.8) — the enum model"; §11.2: a member matches only when it is
// `public`, same name and arity, parameter/return types exactly equal under
// the interface's substitution. A choice listing `IComparable<C>` with a
// non-matching or absent CompareTo was admitted; the record and enum twins
// are rejected.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {
const char* kMain = R"bzl(
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)bzl";
}  // namespace

BEZEL_TEST(sema_choice_interface_conformance_9493,
           wrong_parameter_type_compareto_is_rejected_spec_14_2_rule_7) {
    auto r = runAot(std::string(R"bzl(module M;
choice C: IComparable<C>
  A, B;

  public method CompareTo(other: int): int => 0;
end C;
)bzl") + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "method `CompareTo` does not match interface `IComparable`'s "
           "member `CompareTo` on parameter 1"));
}

BEZEL_TEST(sema_choice_interface_conformance_9493,
           missing_compareto_is_rejected_spec_14_2_rule_7) {
    auto r = runAot(std::string(R"bzl(module M;
choice C: IComparable<C>
  A, B;
end C;
)bzl") + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "choice `C` does not implement interface `IComparable`'s member "
           "`CompareTo`"));
}

BEZEL_TEST(sema_choice_interface_conformance_9493,
           private_compareto_is_rejected_spec_11_2) {
    auto r = runAot(std::string(R"bzl(module M;
choice C: IComparable<C>
  A, B;

  private method CompareTo(other: C): int => 0;
end C;
)bzl") + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "choice `C` does not implement interface `IComparable`'s member "
           "`CompareTo`"));
}
