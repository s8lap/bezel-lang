// tests/codegen/closure_conditional_capture_cell_tombstone_9569_test.cpp
//
// Spec: §27.5 (a closure captures a local by reference through a shared
// cell), §28.9 ("Runtime management governs the *function value itself*" —
// a runtime-managed object is released exactly once), §28.14 (the
// call-bounded default: the callee receives the callback for the duration of
// the call only), v0.360.
//
// THE DEFECT (#9569). A conditional whose one arm is a lambda CAPTURING the
// `for` variable, passed as a call argument, aborted a correct program:
//
//   bezel: fatal: refcount over-release (capture cell) — two releases for one
//   reference; terminating per §28.9            (rc 134)
//
// It is NOT a double release. MEASURED with gdb on the issue's repro: the
// iteration that takes the capturing arm retains cell A once (the env) and
// releases it twice (envdtor, frame) — balanced — and its last drop leaves the
// #4564 TOMBSTONE at A. The next iteration takes the OTHER arm: the `for`
// variable's per-iteration cell is boxed at the loop body's ENTRY, so a new
// cell is allocated, calloc recycles A, no env retains it, and the frame's one
// release found A's tombstone and reported it as an over-release. The
// runtime's premise "boxLocalSlot allocates the cell AT the capture site that
// retains it" is false for this shape. The fix emits `bz_cell_born` after
// every calloc of a refcounted cell's holder, which clears a dead cell's
// tombstone at the recycled address.
//
// WHY #9479 SEEMED TO INTRODUCE IT. Before c1ae98954 the `!`-wrapped merge's
// closure was never released (the #9479 leak), so its env never dropped the
// cell, the count never reached 0 and no tombstone was left. #9479 released
// the closure correctly and so EXPOSED the false positive; the bare (no `!`)
// spelling and the both-lambdas spelling below take the same path, which
// c1ae98954's predicate change does not touch.
//
// ORACLE. `runAot`, the PLAIN AOT path. Under AddressSanitizer (`runAotChecked`
// or the suite-wide `BEZEL_AOT_FORCE_SANITIZE=address`) the allocator's
// quarantine never recycles A, so the abort cannot happen there — MEASURED: the
// ASan build prints the right answer, and with
// `ASAN_OPTIONS=quarantine_size_mb=0` it aborts the same way. So the rows run
// on `runAot`, which is the oracle that is RED without the fix; under the
// forced-ASan suite the same rows additionally assert no sanitizer report.
//
// Each row loops 200 times inside the program (a one-shot run would have no
// recycled address to trip on).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion with the exact expected output and exit code,
// and neither the runtime's §28.9 over-release check nor (under the forced
// ASan suite) AddressSanitizer / LeakSanitizer reported anything.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// The issue's literal repro: the `!`-wrapped mixed merge (capturing producer
// arm, borrow arm). Even i: 5 + i summed = 100 * 5 + 9900 = 10400; odd i:
// 35 * 100 = 3500; total 13900.
BEZEL_TEST(closure_conditional_capture_cell_tombstone_9569,
           issue_repro_bang_wrapped_capturing_arm_passed_as_an_argument) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method Use(f: ((int) -> int)?): int "
        "    if f <> null then return f!(5); end if; "
        "    return 0; "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g: ((int) -> int)? := lambda(x: int) => x * 7; "
        "      t := t + Program.Use((if i mod 2 = 0 then lambda(x: int) => x + i else g)!); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    didNotCrash(runAot(src), 0, "13900\n");
}

// The same merge without the `!` (the issue's vc.bzl): the predicate #9479
// changed answers identically for it, so this spelling aborted independently
// of that pick.
BEZEL_TEST(closure_conditional_capture_cell_tombstone_9569,
           bare_capturing_arm_merge_passed_as_an_argument) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method Use(f: ((int) -> int)?): int "
        "    if f <> null then return f!(5); end if; "
        "    return 0; "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g: ((int) -> int)? := lambda(x: int) => x * 7; "
        "      t := t + Program.Use((if i mod 2 = 0 then lambda(x: int) => x + i else g)); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    didNotCrash(runAot(src), 0, "13900\n");
}

// Both arms producers, only one capturing: no borrow arm at all, so the
// mixed-merge machinery is not involved — the cell's conditional capture is
// the whole cause.
BEZEL_TEST(closure_conditional_capture_cell_tombstone_9569,
           both_arms_lambdas_only_one_capturing_passed_as_an_argument) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method Use(f: ((int) -> int)?): int "
        "    if f <> null then return f!(5); end if; "
        "    return 0; "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      t := t + Program.Use((if i mod 2 = 0 then lambda(x: int) => x + i "
        "                            else lambda(x: int) => x * 7)); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    didNotCrash(runAot(src), 0, "13900\n");
}
