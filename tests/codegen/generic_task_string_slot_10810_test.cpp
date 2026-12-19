// #10810 (§30.1 / §30.3 / §30.11 / §28.9 / §14.1, v0.363): the GENERIC
// `Task<T>` paths at T=string — a generic async method's return, a generic
// async lambda's return, and `TaskCompletionSource<T>.SetResult` /
// `TrySetResult` inside a generic body.
//
// THE RULE. A generic method is emitted once per instantiation, and §14.1 makes
// the specialized body see the substituted type: at T=string a `Task<T>` is a
// `Task<string>`. §30.3 / §28.9: the task's result slot is a live location
// and holds a reference of its OWN (#10771, the non-generic `Task<string>`).
// §30.1: an async method's frame holds its borrowed parameters until the task
// settles. Each consumer below decided from the DECLARED (unsubstituted) `T`
// and so took the non-string path.
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LSan under
// BEZEL_AOT_FORCE_SANITIZE=address), 200 iterations, and the arithmetic the
// program fixes.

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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("heap-use-after-free") == std::string::npos);
}

}  // namespace

// Row 1 — the issue's repro: a GENERIC async method `G<T>(x: T): Task<T>`
// that awaits and returns its by-value parameter, instantiated at T=string and
// read once. RED on r30-c1 by a heap-use-after-free: the specialized frame held
// the caller's argument raw (the #5262 string pin read the formal as `T`, not
// at the substitution) and the result slot held that borrow bare (the return
// edge's `bz_task_str_result_prepare` keyed on a literal `string` T).
// Lengths 2/3/4 over i in 0..<200: 10*2 + 90*3 + 100*4 = 690.
static const char* k_generic_async_return_of_a_param = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static async method G<T>(x: T): Task<T>
    await Task.Delay(0);
    return x;
  end G;
  static method Step(i: int): int
    var t := G(Mk(i));
    return Use(t.Result);
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_generic_task_string_slot_10810,
           generic_async_method_returning_its_by_value_param_at_T_string_spec_30_1_30_3_28_9_v0_363) {
    const std::string source = k_generic_async_return_of_a_param;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "690\n");
    assertNoLeak(r);
}

// Row 2 — the issue's other repro: `SetG<T>(tcs: TaskCompletionSource<T>, x: T)`
// calls `tcs.SetResult(x)`, instantiated at T=string and fed a temporary;
// `.Result` is read twice. RED on r30-c1 by a heap-use-after-free: inside the
// generic body the receiver is `TaskCompletionSource<T>`, so
// tryLowerTcsCall's `tcsStringResult` (a literal `string` element) was false
// and the plain bz_tcs_try_set_result copied the borrowed parameter BARE.
// 690 read twice = 1380.
static const char* k_generic_tcs_set_result_of_a_temp = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static method SetG<T>(tcs: TaskCompletionSource<T>, x: T)
    tcs.SetResult(x);
  end SetG;
  static method Step(i: int): int
    using var tcs := new TaskCompletionSource<string>();
    SetG(tcs, Mk(i));
    return Use(tcs.Task.Result) + Use(tcs.Task.Result);
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_generic_task_string_slot_10810,
           generic_tcs_set_result_of_a_temporary_at_T_string_read_twice_spec_30_11_30_3_28_9_v0_363) {
    const std::string source = k_generic_tcs_set_result_of_a_temp;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1380\n");
    assertNoLeak(r);
}

// Row 3 — the same generic TCS body through `TrySetResult`, called twice
// with two temporaries: the first call wins (its slot takes a reference of
// its own), the second loses (the slot keeps the first value, the second
// temporary is the caller's to give back). The winner's lengths sum to 690,
// plus 1 for the winning call and 0 for the losing one, per iteration: 690 +
// 200 = 890.
static const char* k_generic_tcs_try_set_result_twice = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static method SetG<T>(tcs: TaskCompletionSource<T>, x: T): bool
    return tcs.TrySetResult(x);
  end SetG;
  static method Step(i: int): int
    using var tcs := new TaskCompletionSource<string>();
    var a := SetG(tcs, Mk(i));
    var b := SetG(tcs, Mk(i + 1));
    return Use(tcs.Task.Result) + (if a then 1 else 0) + (if b then 1 else 0);
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_generic_task_string_slot_10810,
           generic_tcs_try_set_result_winner_and_loser_temporaries_at_T_string_spec_30_11_28_9_v0_363) {
    const std::string source = k_generic_tcs_try_set_result_twice;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "890\n");
    assertNoLeak(r);
}

// Row 4 — a generic async method returning the result of a CLOSURE call
// (`return f();` with `f: () -> T`), at T=string, read twice. No parameter
// string is involved, so this row pins the RESULT SLOT alone: RED on r30-c1 by
// a leak of one string per call (7290 B / 400 allocations over 200
// iterations) — the closure's +1 result went into a slot that owned no
// reference, and each sharing read's own reference had nobody to give it
// back. 690 read twice = 1380.
static const char* k_generic_async_return_of_a_closure_result = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static async method G<T>(f: () -> T): Task<T>
    await Task.Delay(0);
    return f();
  end G;
  static method Step(i: int): int
    var t := G(lambda() => Mk(i));
    return Use(t.Result) + Use(t.Result);
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_generic_task_string_slot_10810,
           generic_async_method_returning_a_closure_call_result_at_T_string_spec_30_3_28_9_v0_363) {
    const std::string source = k_generic_async_return_of_a_closure_result;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1380\n");
    assertNoLeak(r);
}

// Row 5 — an EXPRESSION-bodied async lambda `async lambda(): Task<T> => x`
// inside a generic method, at T=string, read twice. RED on r30-c1 by a
// heap-use-after-free: the expression body's `bz_task_str_result_prepare`
// keyed on the body's static type being a literal `string` (it is `T`).
// 690 read twice = 1380.
static const char* k_generic_async_lambda_expression_body = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static method Run<T>(x: T): Task<T>
    var f := async lambda(): Task<T> => x;
    return f();
  end Run;
  static method Step(i: int): int
    var t := Run(Mk(i));
    return Use(t.Result) + Use(t.Result);
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_generic_task_string_slot_10810,
           generic_async_lambda_expression_body_returning_a_capture_at_T_string_spec_30_6_30_3_28_9_v0_363) {
    const std::string source = k_generic_async_lambda_expression_body;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1380\n");
    assertNoLeak(r);
}

// Row 6 — a BLOCK-bodied async lambda `async lambda(): Task<T> => do return
// x; end` inside a generic method, at T=string, read twice. Its `return` goes
// through the async return edge with emitAsyncLambda's result type, which was
// the declared `T`; RED on r30-c1 by a heap-use-after-free (the slot held the
// captured borrow bare). 690 read twice = 1380.
static const char* k_generic_async_lambda_block_body = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static method Run<T>(x: T): Task<T>
    var f := async lambda(): Task<T> => do
      return x;
    end;
    return f();
  end Run;
  static method Step(i: int): int
    var t := Run(Mk(i));
    return Use(t.Result) + Use(t.Result);
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_generic_task_string_slot_10810,
           generic_async_lambda_block_body_returning_a_capture_at_T_string_spec_30_6_30_3_28_9_v0_363) {
    const std::string source = k_generic_async_lambda_block_body;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1380\n");
    assertNoLeak(r);
}
