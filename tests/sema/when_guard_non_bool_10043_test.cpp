// fix #10043 — a non-`bool` `when` guard (a class, an int) in a `case` arm
// PASSED sema and ABORTED codegen with the LLVM verifier's "Branch condition
// is not 'i1' type!".
//
// Spec §4.1 (v0.361): "Conditions of `if`/`elif` and `while`, and a
// `case`/`catch` arm's `when` guard (§19.4), require `bool`"; §21.2: "The
// condition must be `bool`." The guard now goes through the same gate
// (`checkConditionIsBool`) the `if`/`elif`/`while` conditions use, so it
// gets the same diagnostic text with the context word "`when` guard".
//
// RED WITHOUT THE FIX: the programs reached codegen and aborted, so the
// diagnostic asserted below is absent.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::diagnosticMessageContains;

namespace {

const char* kMsg =
    "the `when` guard condition must be `bool` (\xC2\xA7""21.2)";

bool reportsAtLineCol(const JitResult& r, const std::string& lineCol) {
    const std::string needle = ":" + lineCol + ": " + kMsg;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(needle) != std::string::npos) return true;
    return false;
}

std::size_t countMsg(const JitResult& r) {
    std::size_t n = 0;
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::size_t pos = 0;
        while ((pos = d.message.find(kMsg, pos)) != std::string::npos) {
            ++n;
            pos += 1;
        }
    }
    return n;
}

void expectRefused(const JitResult& r, const std::string& lineCol) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(reportsAtLineCol(r, lineCol));
    BEZEL_EXPECT_EQ(countMsg(r), std::size_t{1});
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
}

}  // namespace

// Expression `case`, a class value as the guard (the issue's c_guard_cls).
BEZEL_TEST(sema_when_guard_non_bool_10043,
           class_guard_in_case_expression_is_refused_spec_4_1) {
    auto r = runAot(R"bzl(module P;

public class Box
end Box;

public class Program
  public static method Main(): int
    var b := new Box();
    var k := 3;
    var r := (case k of
      var t when b => 1,
      _ => 2
    );
    Console.WriteLine(r);
    return 0;
  end Main;
end Program;
)bzl");
    expectRefused(r, "11:18");
}

// Statement `case`, an int as the guard.
BEZEL_TEST(sema_when_guard_non_bool_10043,
           int_guard_in_case_statement_is_refused_spec_4_1) {
    auto r = runAot(R"bzl(module P;

public class Program
  public static method Main(): int
    var k := 3;
    case k of
      var t when k => Console.WriteLine("a"),
      _ => Console.WriteLine("b")
    end case;
    return 0;
  end Main;
end Program;
)bzl");
    expectRefused(r, "7:18");
}

// Statement `case`, a class value as the guard (c_guard_stmt).
BEZEL_TEST(sema_when_guard_non_bool_10043,
           class_guard_in_case_statement_is_refused_spec_4_1) {
    auto r = runAot(R"bzl(module P;

public class Box
end Box;

public class Program
  public static method Main(): int
    var b := new Box();
    var k := 3;
    case k of
      var t when b => Console.WriteLine("a"),
      _ => Console.WriteLine("b")
    end case;
    return 0;
  end Main;
end Program;
)bzl");
    expectRefused(r, "11:18");
}
