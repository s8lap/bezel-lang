// #10848 (§12.1): "an `override` that matches no visible virtual member is a
// compile error". The refusal of a name no ancestor declares (#10838) stayed
// silent under a built-in exception class, although that class's surface is
// listed (§31). The imported-base half is in
// tests/module/imported_override_no_base_member_10848_test.cpp.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

void expectRejected(const JitResult& r, const std::string& needle) {
    BEZEL_EXPECT_TRUE(hasErrorContaining(r, needle));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

}  // namespace

// Directly under `Exception`.
BEZEL_TEST(override_no_base_member_beyond_imports_10848,
           undeclared_name_under_builtin_exception_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
public class E: Exception
  public override method Bogus(): int => 2;
end E;
public class Program
  public static method Main(): int
    Console.WriteLine(new E().Bogus().ToString());
    return 0;
  end Main;
end Program;
)");
    expectRejected(r, "`override Bogus` matches no virtual member: no base class declares a member named `Bogus`");
}

// Through user classes, down to a built-in exception further up the family.
BEZEL_TEST(override_no_base_member_beyond_imports_10848,
           undeclared_name_under_user_exception_chain_rejected_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
public class E: ArgumentException
  public constructor() base("e"); end constructor;
end E;
public class E2: E
  public constructor() base(); end constructor;
  public override property Bogus: int => 2;
end E2;
public class Program
  public static method Main(): int
    Console.WriteLine(new E2().Bogus.ToString());
    return 0;
  end Main;
end Program;
)");
    expectRejected(r, "`override Bogus` matches no virtual member: no base class declares a member named `Bogus`");
}
