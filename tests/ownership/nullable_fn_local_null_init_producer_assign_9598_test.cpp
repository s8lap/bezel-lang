// Regression test for issue #9598 — a NULLABLE function-typed local
// initialised from `null` and given a value by `??=` (or `:=`) from a +1
// PRODUCER (a lambda literal) leaked the closure cell.
//
// THE RULE. §28.9 (v0.360): a function value is runtime-managed and lives
// until its last holder lets go; every holder gives back exactly the
// reference it took. §6.6 (v0.360): `x ??= e` is an assignment, not a
// read-modify-write. The producer's +1 transfers into the slot.
//
// THE DEFECT. The `null`-initialised nullable local was admitted to the
// owned-alias classification (so its scope-end release was armed) only when
// some assignment gave it an `Array` element read (#9327 / #9365); an
// assignment from a producer was not read, so the release was never armed.
//
// ORACLE. `runAotChecked` (ASan + LeakSanitizer), each loop 200x.
//
// per §28.9, §6.6, §27.5, v0.360 (issue #9598)

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing and AddressSanitizer did not fire.
void assertNoSanitizerReport(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program compiled, the sanitizer leg really ran (a toolchain SKIP fails
// the row), it exited normally with the exact expected output, and neither
// sanitizer fired.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoSanitizerReport(r);
}

}  // namespace

BEZEL_TEST(nullable_fn_local_null_init_producer_assign_9598,
           issue_repro_null_init_coalesce_assign_lambda_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var g: (() -> int)? := null;
      g ??= lambda() => 2;
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "400\n");
}

BEZEL_TEST(nullable_fn_local_null_init_producer_assign_9598,
           null_init_plain_assign_lambda_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var g: (() -> int)? := null;
      g := lambda() => 2;
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "400\n");
}

BEZEL_TEST(nullable_fn_local_null_init_producer_assign_9598,
           coalesce_assign_then_plain_assign_lambda_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var g: (() -> int)? := null;
      g ??= lambda() => 2;
      acc := acc + g!();
      g := lambda() => 3;
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "1000\n");
}

BEZEL_TEST(nullable_fn_local_null_init_producer_assign_9598,
           non_null_init_coalesce_assign_does_not_store_spec_6_6) {
    const std::string src = R"BZL(
module P;
import System;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var g: (() -> int)? := lambda() => 1;
      g ??= lambda() => 2;
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "200\n");
}

BEZEL_TEST(nullable_fn_local_null_init_producer_assign_9598,
           captured_null_init_coalesce_assign_lambda_spec_27_5) {
    const std::string src = R"BZL(
module P;
import System;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var g: (() -> int)? := null;
      var h := lambda() => g!() + 1;
      g ??= lambda() => 2;
      acc := acc + h();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "600\n");
}

