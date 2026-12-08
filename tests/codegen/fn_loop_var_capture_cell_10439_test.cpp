// tests/codegen/fn_loop_var_capture_cell_10439_test.cpp
//
// Spec: §27.5 (a closure captures a variable by reference through a shared
// cell), §28.9 (v0.361, *Runtime-managed types*: a function value is released
// exactly once, when its last holder lets go; a function-typed local carries no
// disposal obligation of its own), §21.4 (a `for` variable is a fresh binding on
// every iteration).
//
// THE DEFECT (#10439). #9543 lane G made a captured function-typed `for`
// variable's per-iteration capture cell a COUNTED cell: it is boxed at the loop
// body's entry, takes its own reference to the element there, every capturing
// environment retains it, and the frame drops its reference through
// `bz_cell_release_closure`. Two halves of that were missing:
//
//   (1) No `bz_cell_born` after the cell's calloc (#9569's guard). When the
//       capturing lambda sits on one arm of a conditional, an iteration that
//       skips it holds a cell no env retained; calloc recycles the previous
//       iteration's dead (tombstoned) cell address, and the frame's single
//       release read the tombstone as an over-release:
//         bezel: fatal: refcount over-release (capture cell) — two releases
//         for one reference; terminating per §28.9            (rc 134)
//   (2) The frame's release was registered at the capture site, so every exit
//       lowered BEFORE that site (`continue`, `break`, `return`) never released
//       the cell or the element reference it holds: one cell and one closure
//       leaked per such iteration.
//
// ORACLES. Rows (1) run on `runAot`, the PLAIN AOT path: under AddressSanitizer
// the allocator's quarantine never recycles the dead cell's address, so the
// abort cannot happen there (MEASURED, as for #9569: the ASan build prints the
// right answer and `ASAN_OPTIONS=quarantine_size_mb=0` makes it abort). Rows
// (2) are leaks, which only LeakSanitizer sees, so they run on `runAotChecked`.
// Every program loops 200 times.
//
// Every row is RED on r30-c1 @ 3733d7373 (the lane G tip) and GREEN with the fix.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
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

// The program ran to exit code 0 with the exact expected output, and neither
// the runtime's §28.9 over-release check nor AddressSanitizer / LeakSanitizer
// reported anything.
void didNotCrash(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// The issue's literal repro: `f` captured by a lambda inside an `if` arm. On
// 3733d7373: rc 134, the over-release abort. Total 121500 (the issue's hand
// trace).
static const char* k_issue_repro = R"BZL(
module M;
import System;

public class Program
  public static method Run(n: int): int
    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1, lambda() => n + 2, lambda() => n + 3];
    var r := 0;
    for var f in fs do
      if r mod 2 = 0 then
        var k := lambda() => f() + 1;
        r := r + k();
      end if;
      r := r + f();
    end for;
    return r;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_fn_loop_var_capture_cell_10439,
           issue_repro_fn_for_var_captured_in_an_if_arm_spec_27_5_28_9_v0_361) {
    didNotCrash(runAot(k_issue_repro), "121500\n");
}

// The #9569 shape on a function-typed loop variable: a conditional expression
// whose one arm captures `f`, passed as an argument. On 3733d7373: rc 134.
// Per call: n even gives (n+1) + (n+1) + (n+3) + (n+3) = 4n + 8, n odd gives
// (n+1) + (n+2) + (n+2) + (n+4) = 4n + 9; over n < 200: 79600 + 800 + 900 =
// 81300.
static const char* k_conditional_argument = R"BZL(
module M;
import System;

public class Program
  public static method Apply(g: () -> int): int return g(); end Apply;
  public static method Run(n: int): int
    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1, lambda() => n + 2, lambda() => n + 3];
    var r := 0;
    for var f in fs do
      r := r + Apply((if r mod 2 = 0 then lambda() => f() + 1 else f));
    end for;
    return r;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_fn_loop_var_capture_cell_10439,
           fn_for_var_captured_in_one_arm_of_a_conditional_argument_spec_27_5_28_9_v0_361) {
    didNotCrash(runAot(k_conditional_argument), "81300\n");
}

// A `continue` ahead of the capture site: the iterations that take it (the
// second and fourth) must still give back the cell and the element reference it
// took. On 3733d7373 under LeakSanitizer: 1400 allocations leaked (400 cells).
// Per call: 2n+1, +1, +(2n+5), +1 = 4n + 8; over n < 200: 79600 + 1600 = 81200.
static const char* k_continue_before_capture = R"BZL(
module M;
import System;

public class Program
  public static method Run(n: int): int
    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1, lambda() => n + 2, lambda() => n + 3];
    var r := 0;
    for var f in fs do
      if r mod 2 = 1 then
        r := r + 1;
        continue;
      end if;
      var k := lambda() => f() + 1;
      r := r + k() + f();
    end for;
    return r;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_fn_loop_var_capture_cell_10439,
           continue_before_the_capture_releases_the_fn_for_var_cell_spec_27_5_28_9_v0_361) {
    didNotCrash(runAotChecked(k_continue_before_capture), "81200\n");
}

// A `return` from inside the loop ahead of the capture site (the fourth
// iteration takes it). On 3733d7373 under LeakSanitizer: 800 allocations
// leaked. Per call: n+1, +(n+2) = 2n+3, +(n+3) = 3n+6 > 3n+4 returns; over
// n < 200: 59700 + 1200 = 60900.
static const char* k_return_before_capture = R"BZL(
module M;
import System;

public class Program
  public static method Run(n: int): int
    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1, lambda() => n + 2, lambda() => n + 3];
    var r := 0;
    for var f in fs do
      if r > 3 * n + 4 then return r; end if;
      var k := lambda() => f() + 1;
      r := r + k();
    end for;
    return r;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_fn_loop_var_capture_cell_10439,
           return_before_the_capture_releases_the_fn_for_var_cell_spec_27_5_28_9_v0_361) {
    didNotCrash(runAotChecked(k_return_before_capture), "60900\n");
}
