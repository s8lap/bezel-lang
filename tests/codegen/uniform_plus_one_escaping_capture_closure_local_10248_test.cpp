// #10248 — a FRESH closure local captured by a lambda that ESCAPES the call,
// and then CALLED by the declaring frame after the capturer's env has died, is
// a heap-use-after-free.
//
// SPEC. §28.9 (v0.361): a function value is runtime-managed and "every
// function-value holder releases exactly one reference"; §27.5: the capture
// cell is released by the environment's destructor. Under that rule the
// ENVIRONMENT is a holder too: it takes a reference of its OWN at the capture
// store and gives it back in its destructor, and the declaring frame keeps
// and releases its own reference at scope end.
//
// THE SHAPE. `f` is a FRESH closure local (`var f: Fn := lambda() => k + 1;`),
// so the frame holds its own +1. The escaping capturer (the lazy `Where`
// predicate, retained by the query value per stdlib §5 *Callback retention*)
// captures it. If the capture TRANSFERS the local's own reference into the
// environment, the environment's destructor gives that reference back and the
// frame's later `f()` reads a freed closure.
//
// MEASURED on the fix's parent tree (the row is RED there):
//   `ERROR: AddressSanitizer: heap-use-after-free` on the second `f()`.
//
// MEASURED on the tip (r30-c1): the program prints 20694 and neither
// AddressSanitizer nor LeakSanitizer fires.
//
// The value: `r.Count` is the number of elements of [1,2,3] below `f()` =
// `k + 1` (594 over the 200 calls), and `f()` sums to 20100, so 20694.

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
// AddressSanitizer nor LeakSanitizer fired. A use-after-free is reported by
// the sanitizer as an AddressSanitizer report, so "no report" is the
// no-use-after-free half of the row.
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

// The issue's own repro, verbatim in shape: a fresh closure local captured by
// an escaping lambda (a lazy `Where` predicate) and called by the frame after
// the query value has gone.
BEZEL_TEST(uniform_plus_one_escaping_capture_closure_local_10248,
           issue_repro_fresh_closure_local_captured_by_an_escaping_lambda_spec_27_5_28_9_v0_361) {
    const JitResult r = runAotChecked(R"BZ(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k0: int) var k := k0; this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Q(xs: Array<int>, k: int): int
    var f: Fn := lambda() => k + 1;
    var r := xs.Where(lambda(x: int) => x < f()).ToArray();
    return r.Count + f();
  end Q;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var xs: Array<int> := [1, 2, 3];
      t := t + Program.Q(xs, i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "20694\n");
    assertNoLeak(r);
}
