// #10839 (§12.1 / §12.5, v0.365), across a module boundary: "a `private`
// virtual member can be overridden only where §11.6 makes it visible … and an
// `internal` one only in the base's module", and "A class that inherits an
// abstract member it cannot see (§12.1) cannot override it, so it must itself be
// `abstract`". The importer keeps hidden virtual members as slot stubs
// (#10785); an `override` of one used to replace the slot's body, and a
// concrete class under a hidden abstract member reached the linker.
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAotModules;

namespace {

JitResult runApp(const std::string& decls, const std::string& call) {
    return runAotModules(
        {ModuleSource{"Lib", R"(
module Lib;
import System;
public class Root
  private virtual method P(): int => 1;
  internal virtual method I(): int => 1;
  public method Use(): int => this.P() + this.I();
end Root;
public abstract class AbsI
  internal abstract method H(): int;
  public method Use(): int => this.H();
end AbsI;
public abstract class AbsP
  private abstract method H(): int;
  public method Use(): int => this.H();
end AbsP;
public class DoneI: AbsI
  internal override method H(): int => 4;
end DoneI;
)"},
         ModuleSource{"App", "module App;\nimport System;\nimport Lib;\n" + decls +
                                 "public class Program\n"
                                 "  public static method Main(): int\n"
                                 "    Console.WriteLine(" + call + ");\n"
                                 "    return 0;\n"
                                 "  end Main;\n"
                                 "end Program;\n"}},
        "App");
}

void expectRejected(const JitResult& r, const std::string& needle) {
    bool found = false;
    for (const auto& d : r.diagnostics.diagnostics())
        found = found || (d.severity == bezel::Severity::Error &&
                          d.message.find(needle) != std::string::npos);
    BEZEL_EXPECT_TRUE(found);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

}  // namespace

// The base accepted this and ran the derived body through `Root.Use`.
BEZEL_TEST(imported_override_invisible_base_member_10839,
           private_override_of_imported_private_virtual_rejected_spec_12_1) {
    auto r = runApp(
        "public class D: Root\n"
        "  private override method P(): int => 2;\n"
        "end D;\n",
        "new D().Use().ToString()");
    expectRejected(r, "`override P` matches no virtual member: `Root`'s `P` is `private`");
}

// An `internal` member is overridable only in its own module.
BEZEL_TEST(imported_override_invisible_base_member_10839,
           internal_override_of_imported_internal_virtual_rejected_spec_12_1) {
    auto r = runApp(
        "public class D: Root\n"
        "  internal override method I(): int => 2;\n"
        "end D;\n",
        "new D().Use().ToString()");
    expectRejected(r, "`Root`'s `I` is `internal` to another module, so it is not visible here and is no override target");
}

// The distinct public `H` used to satisfy the obligation; the link failed.
BEZEL_TEST(imported_override_invisible_base_member_10839,
           concrete_class_under_imported_internal_abstract_rejected_spec_12_5) {
    auto r = runApp(
        "public class D: AbsI\n"
        "  public method H(): int => 2;\n"
        "end D;\n",
        "new D().Use().ToString()");
    expectRejected(r, "`AbsI`'s `H` is `internal` to another module, so `D` cannot see it or override it and must be `abstract`");
}

// The same for a `private abstract` member.
BEZEL_TEST(imported_override_invisible_base_member_10839,
           concrete_class_under_imported_private_abstract_rejected_spec_12_5) {
    auto r = runApp(
        "public class D: AbsP\n"
        "  public method H(): int => 2;\n"
        "end D;\n",
        "new D().Use().ToString()");
    expectRejected(r, "`AbsP`'s `H` is `private`, so `D` cannot see it or override it and must be `abstract`");
}

// Boundary control: an exporter's class implements the `internal abstract`
// member, so a consumer class deriving it inherits the implementation. Red under
// a fix that judges every class between the two from the consumer's module.
BEZEL_TEST(imported_override_invisible_base_member_10839,
           subclass_of_an_exporter_implementation_of_internal_abstract_admitted_spec_12_5) {
    auto r = runApp("public class D: DoneI\n"
                    "end D;\n",
                    "new D().Use().ToString()");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "4\n");
}
