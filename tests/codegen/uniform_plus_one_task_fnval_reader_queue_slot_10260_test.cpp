// #10260 — a reader of a `Task<Fn>` result that STORES the value into a
// stamped `Queue<Fn>` slot leaks the closure.
//
// SPEC. §28.9 (v0.361): every function-value holder releases exactly one
// reference; §28.11: a container's element slot owns the reference it holds
// and gives it back; §30.5: a `Task<T>` for a runtime-managed `T` owns the
// result it produces and every awaiter receives a borrow of it. So the
// reference that travels from the task to the slot is released exactly once:
// by the task's teardown (if the task still holds it) or by the slot's
// give-back — never twice and never not at all.
//
// THE SHAPE. `await tk` is a DISOWNING read (the task's reference is handed
// over), and the stamped `Queue<Fn>` slot takes a reference OF ITS OWN, so
// the disowned reference balances nothing: nobody released it.
//
// MEASURED on the fix's parent tree (the row is RED there):
//   `SUMMARY: AddressSanitizer: 15200 byte(s) leaked in 600 allocation(s)`
//   — the 64 B closure and its env, allocated in the async resume, 3
//   allocations per call, over the 200 calls.
//
// MEASURED on the tip (r30-c1): the program prints 19900 and LeakSanitizer
// counts nothing.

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
// AddressSanitizer nor LeakSanitizer fired.
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_FALSE(bezel::test::aot_detail::hasSanitizerReport(
        diagnosticText(r)));
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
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

// The issue's own repro, verbatim in shape: the reader of a `Task<Fn>` result
// stores the value into a stamped `Queue<Fn>` slot.
//
// The 200 calls are the leak amplifier: one leaked closure per call is 3
// allocations, which LSan reports; a single call is under the sanitizer's
// noise floor.
BEZEL_TEST(uniform_plus_one_task_fnval_reader_queue_slot_10260,
           issue_repro_task_fnval_reader_stored_into_a_stamped_queue_slot_spec_28_9_28_11_30_5_v0_361) {
    const JitResult r = runAotChecked(R"BZ(
module M;
import System;
import System.Collections;
type Fn := () -> int;
public class Program
  static async method A(k: int): Task<Fn>
    return lambda() => k;
  end A;
  public static async method Main(): Task<int>
    var t := 0;
    var q := new Queue<Fn>();
    for var i in 0 ..< 200 do
      do
        using var tk := Program.A(i);
        var o := await tk;
        q.Enqueue(o!);
      end;
      t := t + q.Dequeue()();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "19900\n");
    assertNoLeak(r);
}
