// Spec-derived regression test for issue #9496: spec §11.8 (v0.360) "A
// conforming type declares `class Meters: INumber<Meters>` and supplies the
// static members with exact signatures"; §10.5 / §14.2 rule 4: the enum must
// provide matching public members for every interface member. An enum that
// lists an interface with a STATIC member and declares none was admitted; the
// record twin is rejected by Resolver::checkStaticInterfaceConformance.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

BEZEL_TEST(sema_enum_interface_static_member_9496,
           enum_without_static_member_is_rejected_spec_11_8) {
    auto r = runAot(R"bzl(module M;
public interface IHasStatic static method Make(): int; end IHasStatic;
public enum E: IHasStatic
  A, B;
end E;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "enum `E` does not implement static interface member `Make` of "
           "`IHasStatic`"));
}

BEZEL_TEST(sema_enum_interface_static_member_9496,
           enum_with_wrong_signature_static_is_rejected_spec_11_8) {
    auto r = runAot(R"bzl(module M;
public interface IHasStatic static method Make(): int; end IHasStatic;
public enum E: IHasStatic
  A, B;

  public static method Make(x: int): int => x;
end E;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "enum `E` implements static interface member `Make` of "
           "`IHasStatic` with a different signature"));
}
