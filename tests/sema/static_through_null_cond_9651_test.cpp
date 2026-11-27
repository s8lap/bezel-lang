// fix #9651 (completes #9615) — a STATIC member reached through an instance
// receiver with the `?.` spelling is refused like the `.` spelling (§22.12,
// §7.5, v0.360).
//
// §22.12: "a static member must be accessed through the type name, not an
// instance". §7.5: `x?.M` performs the same access `x.M` does for a non-null
// `x`, so the two spellings of one member may not disagree. MEASURED on the
// base (r30-c1 @ 8991ade75): `hn.S` / `hn.S(1)` were refused with the
// diagnostic below, while `hn?.S` / `hn?.S(1)` were ACCEPTED and lowered to
// nothing (the #2434 degrade), for a class, record and interface receiver.
//
// Every reject row pins the diagnostic text AND its line:column. Twins: an
// instance method through `?.`, and a static member through the TYPE NAME.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

const char* kMsg =
    "static member `S` must be accessed through the type name, not an "
    "instance (\xC2\xA7""22.12)";

// `Main`'s body is line 9 of every program below; `use` is the statement.
std::string classProg(const std::string& use) {
    return "module M;\n"
           "public class H\n"
           "  public static method S(x: int): int => x;\n"
           "  public method I(x: int): int => x + 1;\n"
           "end H;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    var hn: H? := new H();\n"
           "    " + use + "\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

std::string recordProg(const std::string& use) {
    return "module M;\n"
           "public record H(V: int)\n"
           "  public static method S(x: int): int => x;\n"
           "  public method I(x: int): int => x + V;\n"
           "end H;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    var hn: H? := new H(1);\n"
           "    " + use + "\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

std::string ifaceProg(const std::string& use) {
    return "module M;\n"
           "public interface H\n"
           "  static method S(x: int): int;\n"
           "  method I(x: int): int;\n"
           "end H;\n"
           "public class K : H\n"
           "  public method I(x: int): int => x + 1;\n"
           "  public static method S(x: int): int => x;\n"
           "end K;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    var hn: H? := new K();\n"
           "    " + use + "\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

void expectRefusedAt(const bezel::test::JitResult& r, int line, int col) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    const std::string at = ":" + std::to_string(line) + ":" +
                           std::to_string(col) + ": " + kMsg;
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, at.c_str()));
}

}  // namespace

BEZEL_TEST(static_through_null_cond_9651, class_call_form_is_refused_spec_22_12) {
    expectRefusedAt(runAot(classProg("var a := hn?.S(1);")), 9, 14);
}

BEZEL_TEST(static_through_null_cond_9651, class_reference_form_is_refused_spec_22_12) {
    expectRefusedAt(runAot(classProg("var a := hn?.S;")), 9, 14);
}

BEZEL_TEST(static_through_null_cond_9651, record_call_form_is_refused_spec_22_12) {
    expectRefusedAt(runAot(recordProg("var a := hn?.S(1);")), 9, 14);
}

BEZEL_TEST(static_through_null_cond_9651, record_reference_form_is_refused_spec_22_12) {
    expectRefusedAt(runAot(recordProg("var a := hn?.S;")), 9, 14);
}

BEZEL_TEST(static_through_null_cond_9651, interface_call_form_is_refused_spec_22_12) {
    expectRefusedAt(runAot(ifaceProg("var a := hn?.S(1);")), 13, 14);
}

BEZEL_TEST(static_through_null_cond_9651, interface_reference_form_is_refused_spec_22_12) {
    expectRefusedAt(runAot(ifaceProg("var a := hn?.S;")), 13, 14);
}

// Twins that stay accepted: `?.` over an INSTANCE method, and a static member
// reached through the TYPE NAME.
BEZEL_TEST(static_through_null_cond_9651, instance_method_and_type_name_twins_still_run_spec_22_12) {
    auto r = runAot(classProg(
        "var a := hn?.I(1) ?? 0; var b := H.S(5); "
        "Console.WriteLine(a + b);"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
}
