// Spec-derived regression test for issue #9805 (spec §11.2 *Interface
// declaration*, §11.8 *Static interface members*, §14.2 rule 7, v0.376).
//
// §11.8: a static interface member is "a contract the conforming type — not an
// instance — must satisfy". Three shapes were admitted without the member: a
// CHOICE that lists the interface, a witness that is not `public` (§11.2: "A
// member matches an interface member when it is declared `public`"), and every
// NESTED type (§11.6).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

namespace {

// True iff the program that declares `decls` is refused because the `kind` `L`
// does not supply `Show`.
bool owesShow(const char* kind, const std::string& decls) {
    auto r = runAot(
        "module M; import System; "
        "public interface IP static method Show(x: int): int; end IP; " +
        decls +
        " public class Program public static method Main(): int "
        "Console.WriteLine(1); return 0; end Main; end Program;");
    return !r.ran &&
           diagnosticMessageContains(
               r, (std::string(kind) +
                   " `L` does not implement static interface member `Show`")
                      .c_str());
}

const std::string kPrivate =
    " private static method Show(x: int): int => x + 1; ";

}  // namespace

BEZEL_TEST(interface_static_member_conformance_9805,
           choice_owes_the_static_member_spec_14_2_rule_7) {
    BEZEL_EXPECT_TRUE(owesShow("choice", "public choice L: IP A, B; end L;"));
}

BEZEL_TEST(interface_static_member_conformance_9805,
           witness_must_be_public_spec_11_2) {
    BEZEL_EXPECT_TRUE(owesShow("class", "public class L: IP" + kPrivate + "end L;"));
    BEZEL_EXPECT_TRUE(
        owesShow("enum", "public enum L: IP A, B;" + kPrivate + "end L;"));
    BEZEL_EXPECT_TRUE(
        owesShow("record", "public record L(N: int): IP" + kPrivate + "end L;"));
}

BEZEL_TEST(interface_static_member_conformance_9805,
           nested_type_owes_the_static_member_spec_11_6_11_8) {
    auto nested = [](const std::string& decl) {
        return "public class Out public class In " + decl + " end In; end Out;";
    };
    BEZEL_EXPECT_TRUE(owesShow("class", nested("public class L: IP end L;")));
    BEZEL_EXPECT_TRUE(owesShow("enum", nested("public enum L: IP A, B; end L;")));
    BEZEL_EXPECT_TRUE(
        owesShow("choice", nested("public choice L: IP A, B; end L;")));
}

// Control. Catches a fix that judges a nested class by its own members only:
// §14.2 rule 1 admits a witness that "a base class declares".
BEZEL_TEST(interface_static_member_conformance_9805,
           nested_class_may_inherit_the_witness_spec_14_2_rule_1) {
    auto r = runAot(
        "module M; import System; "
        "public interface IP static method Show(x: int): int; end IP; "
        "public class Base public static method Show(x: int): int => x + 1; "
        "end Base; "
        "public class Out public class L: Base, IP end L; end Out; "
        "public class Program public static method Main(): int "
        "Console.WriteLine(Out.L.Show(1)); return 0; end Main; end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}
