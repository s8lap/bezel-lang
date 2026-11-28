// Spec-derived regression tests for issue #9794, the property twin of #9494:
// spec §11.2 (v0.360) "A member matches an interface member when it is
// declared `public`, ..."; §14.2 rule 1 (class) / rule 2 (record) require
// matching members. `Resolver::checkAbstractImplementations` refused a
// non-public METHOD witness (#9494) but accepted a private / internal /
// protected PROPERTY or INDEXER as the witness of an interface property.
//
// Scope measured before the fix: see the commit body.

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

BEZEL_TEST(sema_interface_property_public_witness_9794,
           class_private_property_is_rejected_spec_11_2) {
    auto r = runAot(std::string(R"bzl(module M;
public interface IP
  property V: int;
end IP;
public class C: IP
  private property V: int
    get => 1;
    set;
  end V;
end C;
)bzl") + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "class `C` does not implement interface property `V`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "`public`"));
}

BEZEL_TEST(sema_interface_property_public_witness_9794,
           class_internal_property_is_rejected_spec_11_2) {
    auto r = runAot(std::string(R"bzl(module M;
public interface IP
  property V: int;
end IP;
public class C: IP
  internal property V: int
    get => 1;
    set;
  end V;
end C;
)bzl") + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "class `C` does not implement interface property `V`"));
}

BEZEL_TEST(sema_interface_property_public_witness_9794,
           record_private_property_is_rejected_spec_14_2) {
    auto r = runAot(std::string(R"bzl(module M;
public interface IP
  property V: int;
end IP;
public record R(x: int): IP
  private property V: int
    get => x;
    set;
  end V;
end R;
)bzl") + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "record `R` does not implement interface property `V`"));
}

BEZEL_TEST(sema_interface_property_public_witness_9794,
           class_private_indexer_is_rejected_spec_11_2_23_4) {
    auto r = runAot(std::string(R"bzl(module M;
public interface IX
  readonly property [i: int]: int;
end IX;
public class C: IX
  private property [i: int]: int => i;
end C;
)bzl") + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "class `C` does not implement interface `IX`'s indexer"));
}
