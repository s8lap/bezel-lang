// #10848 (§12.1): "an `override` that matches no visible virtual member is a
// compile error". An imported ancestor used to silence the refusal, so an
// `override` of a name nothing declares compiled into a new, unrelated member.
// The artifact carries every member an `override` can target (§2.8.2).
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

JitResult runApp(const std::string& decls, const std::string& body) {
    return runAotModules(
        {ModuleSource{"Lib", R"(
module Lib;
import System;
public class Root
  public virtual method F(): int => 1;
end Root;
public class Mid<T>: Root
  public virtual method G(x: T): int => 1;
  public virtual property P: int => 1;
end Mid;
public abstract class Src: Stream
end Src;
public class Boom: Exception
  public constructor() base("boom"); end constructor;
end Boom;
)"},
         ModuleSource{"App", "module App;\nimport System;\nimport Lib;\n" + decls +
                                 "public class Program\n"
                                 "  public static method Main(): int\n" +
                                 body +
                                 "    return 0;\n"
                                 "  end Main;\n"
                                 "end Program;\n"}},
        "App");
}

void expectRejected(const JitResult& r, const std::string& name) {
    const std::string needle = "`override " + name + "` matches no virtual member";
    bool found = false;
    for (const auto& d : r.diagnostics.diagnostics())
        found = found || (d.severity == bezel::Severity::Error &&
                          d.message.find(needle) != std::string::npos);
    BEZEL_EXPECT_TRUE(found);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

}  // namespace

// The issue's shape.
BEZEL_TEST(imported_override_no_base_member_10848,
           undeclared_name_over_imported_base_rejected_spec_12_1) {
    auto r = runApp(
        "public class D: Root\n"
        "  public override method Bogus(): int => 2;\n"
        "end D;\n",
        "");
    expectRejected(r, "Bogus");
}

// An imported generic base, itself derived, and a local class between.
BEZEL_TEST(imported_override_no_base_member_10848,
           undeclared_name_through_imported_generic_chain_rejected_spec_12_1) {
    auto r = runApp(
        "public class Between: Mid<int>\n"
        "end Between;\n"
        "public class D: Between\n"
        "  public override property Bogus: int => 2;\n"
        "end D;\n",
        "");
    expectRejected(r, "Bogus");
}

// An imported class over a built-in exception.
BEZEL_TEST(imported_override_no_base_member_10848,
           undeclared_name_under_imported_exception_class_rejected_spec_12_1) {
    auto r = runApp(
        "public class D: Boom\n"
        "  public constructor() base(); end constructor;\n"
        "  public override method Bogus(): int => 2;\n"
        "end D;\n",
        "");
    expectRejected(r, "Bogus");
}

// Boundary control: a built-in class base has no member list to read, and the
// import keeps it. Red under a fix that treats every imported ancestor's member
// list as the whole of what it declares.
BEZEL_TEST(imported_override_no_base_member_10848,
           builtin_member_override_under_imported_stream_base_admitted_spec_12_1) {
    auto r = runApp("public abstract class D: Src\n"
                    "  public override property CanRead: bool => true;\n"
                    "  public override method Flush() end Flush;\n"
                    "end D;\n",
                    "    Console.WriteLine(\"ok\");\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "ok\n");
}
