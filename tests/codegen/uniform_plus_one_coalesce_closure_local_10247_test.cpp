// #10247 — a `??` join of a nullable closure local and a FRESH lambda, handed
// to a closure SINK, leaks the lambda's whole closure on every call.
//
// SPEC. §28.9 (v0.361): a function value is runtime-managed and "every
// function-value holder releases exactly one reference"; stdlib §5 *Callback
// retention* (a container that holds a callback holds it until it lets go).
// The join's result is ONE reference: the borrow arm's own reference is
// retained on the join's non-null edge and the fresh arm's +1 is the join's
// own on the null edge, so the sink receives exactly one reference and gives
// it back exactly once.
//
// THE SHAPE. `n` is a nullable function-typed local (a BORROW); the right arm
// is a fresh inline lambda (a +1 PRODUCER); the join's value is stored into
// an `Array<Fn>` element slot, which takes a reference of its own.
//
// MEASURED on the fix's parent tree (the row is RED there):
//   `SUMMARY: AddressSanitizer: 15200 byte(s) leaked in 600 allocation(s)`
//   over the 200 calls — the lambda's closure and its env, 3 allocations per
//   call, stranded because the sink retained the join's value on top of the
//   producer's own reference and nobody gave the producer's back.
//
// MEASURED on the tip (r30-c1): the program prints 20100 and LeakSanitizer
// counts nothing.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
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
// AddressSanitizer nor LeakSanitizer fired.
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_FALSE(bezel::test::aot_detail::hasSanitizerReport(
        diagnosticText(r)));
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// The issue's own repro, verbatim in shape: a nullable closure local joined
// with a fresh lambda by `??`, handed to an `Array<Fn>` element slot.
//
// The 200 calls are the leak amplifier: one leaked closure per call is 3
// allocations, which LSan reports; a single call is under the sanitizer's
// noise floor.
BEZEL_TEST(uniform_plus_one_coalesce_closure_local_10247,
           issue_repro_coalesce_of_nullable_closure_local_and_fresh_lambda_spec_28_9_v0_361) {
    const JitResult r = runAotChecked(R"BZ(
module M;
import System;
type Fn := (int) -> int;
public class Program
  static method Run(k: int): int
    var n: Fn? := null;
    var a := new Array<Fn>();
    a.Add(n ?? lambda(x: int) => x + k);
    return a[0](1);
  end Run;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do t := t + Program.Run(i); end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "20100\n");
    assertNoLeak(r);
}
