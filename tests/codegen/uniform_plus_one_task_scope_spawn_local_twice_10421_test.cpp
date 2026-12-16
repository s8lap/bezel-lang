// #10421 — an async lambda bound to a local and passed to `TaskScope.Spawn`
// TWICE crashes (the second `Spawn` hands a freed closure to the scope).
//
// SPEC. §28.9 (v0.361): a function value is runtime-managed and every
// function-value holder releases exactly one reference; stdlib §6.10
// (`TaskScope`): each `Spawn` child holds the callback until it completes.
// So each `Spawn` takes a reference OF ITS OWN, and the local keeps its own
// until its scope ends — spawning the same closure twice is legal and must
// not free it.
//
// THE SHAPE. `f` is an async lambda bound to a local; `scope.Spawn(f)` twice
// hands the SAME closure to two children. If the second `Spawn` steals the
// first one's reference (or the local's), the closure is freed while a child
// still holds it.
//
// MEASURED on the fix's parent tree (the row is RED there):
//   `ERROR: AddressSanitizer: SEGV on unknown address 0x000000000019` — the
//   pc is in the zero page, so a freed or zeroed closure is being invoked.
//   Without a sanitizer: `Segmentation fault`, rc 139.
//
// MEASURED on the tip (r30-c1): the program prints 39800 and neither
// AddressSanitizer nor LeakSanitizer fires.
//
// The value: `c.n` accumulates `k` twice per call, so over the 200 calls it
// is 2 * (0 + 1 + ... + 199) = 39800.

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally, it printed EXACTLY the expected output, and neither
// AddressSanitizer nor LeakSanitizer fired. A SEGV in the spawned child is
// reported by the sanitizer, so "no report" plus "it ran to exit 0" is the
// no-crash half of the row.
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_FALSE(bezel::test::aot_detail::hasSanitizerReport(
        diagnosticText(r)));
}

// LeakSanitizer counted nothing.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// The issue's own repro, verbatim in shape: an async lambda local spawned
// twice into a TaskScope.
BEZEL_TEST(uniform_plus_one_task_scope_spawn_local_twice_10421,
           issue_repro_async_lambda_local_spawned_twice_into_a_task_scope_spec_28_9_stdlib_6_10_v0_361) {
    const JitResult r = runAotChecked(R"BZ(
module M;
import System;
import System.Threading;
public class Counter
  public n: int := 0;
end Counter;
public class Program
  public static async method Run(k: int, c: Counter): Task
    await using var scope := new TaskScope();
    var f := async lambda() => do c.n := c.n + k; end;
    scope.Spawn(f);
    scope.Spawn(f);
    await scope.Join();
  end Run;
  public static async method Main(): Task<int>
    using var c := new Counter();
    for var i in 0 ..< 200 do
      await Program.Run(i, c);
    end for;
    Console.WriteLine(c.n);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "39800\n");
    assertNoLeak(r);
}
