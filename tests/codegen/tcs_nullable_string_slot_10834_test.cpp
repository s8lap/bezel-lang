// #10834 (§30.11 / §30.3 / §28.9 / §7.1, v0.363): `TaskCompletionSource<string?>`
// `SetResult` / `TrySetResult` — the inner task's result slot for a NULLABLE
// string element.
//
// THE RULE. §30.3 / §28.9: a `Task<string>`'s result slot is a live location
// and holds a reference of its OWN (#10771); §30.11: `SetResult(result: T)`
// completes the inner task with `result`, readable until the source is
// disposed. §7.1: `string?` is `string` plus `null` — the same
// runtime-managed reference, so the slot is the same slot. tryLowerTcsCall's
// `tcsStringResult` (and the string escape walk's TCS row that mirrors it)
// required a NON-nullable element, so a `string?` slot took the bare byte
// copy: a borrowed operand dangled there, and a +1 temporary operand was never
// given back.
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LSan under
// BEZEL_AOT_FORCE_SANITIZE=address), 200 iterations, and the arithmetic the
// program fixes. `Pick(i)` is `Mk(i)` for an even `i` and `null` for an odd
// one; the even lengths (2/3/4 over 0..<200) sum to 5*2 + 45*3 + 50*4 = 345.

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

// Row 1 — the issue's NON-GENERIC repro: `SetG(tcs, x: string?)` calls
// `tcs.SetResult(x)` on its by-value parameter, fed a temporary. RED on r30-c1
// by a heap-use-after-free: the slot held the parameter's borrow bare and the
// caller released its temporary after the call.
static const char* k_nongeneric_param_into_tcs = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static method SetG(tcs: TaskCompletionSource<string?>, x: string?)
    tcs.SetResult(x);
  end SetG;
  static method Step(i: int): int
    using var tcs := new TaskCompletionSource<string?>();
    SetG(tcs, (if i mod 2 = 0 then Mk(i) else null));
    return (tcs.Task.Result ?? "").Length;
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_tcs_nullable_string_slot_10834,
           nongeneric_by_value_nullable_string_param_into_tcs_set_result_spec_30_11_30_3_28_9_v0_363) {
    const std::string source = k_nongeneric_param_into_tcs;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "345\n");
    assertNoLeak(r);
}


// Row 2 — the issue's GENERIC repro: `SetG<T>(tcs: TaskCompletionSource<T>,
// x: T)` at T=string? (the element resolves through the substitution to
// `string?`). RED on r30-c1 by a heap-use-after-free.
static const char* k_generic_param_into_tcs = R"BZL(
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
    using var tcs := new TaskCompletionSource<string?>();
    SetG(tcs, (if i mod 2 = 0 then Mk(i) else null));
    return (tcs.Task.Result ?? "").Length;
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_tcs_nullable_string_slot_10834,
           generic_tcs_at_T_nullable_string_set_result_of_a_param_spec_30_11_14_1_v0_363) {
    const std::string source = k_generic_param_into_tcs;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "345\n");
    assertNoLeak(r);
}


// Row 3 — a +1 temporary handed straight to `SetResult`, `.Result` read twice.
// RED on r30-c1 by a leak of one string per call (200 allocations): the bare
// copy took the temporary's reference into a slot that never gives it back.
// 345 read twice = 690.
static const char* k_temp_into_tcs = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Pick(i: int): string? => (if i mod 2 = 0 then Mk(i) else null);
  static method Step(i: int): int
    using var tcs := new TaskCompletionSource<string?>();
    tcs.SetResult(Pick(i));
    return (tcs.Task.Result ?? "").Length + (tcs.Task.Result ?? "").Length;
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_tcs_nullable_string_slot_10834,
           nullable_string_temporary_into_tcs_set_result_read_twice_spec_30_11_28_9_v0_363) {
    const std::string source = k_temp_into_tcs;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "690\n");
    assertNoLeak(r);
}


// Row 4 — a NAMED `string?` local handed to `SetResult` and read afterwards.
// RED on r30-c1 by a leak of one string per call: the escape walk read the
// local as escaping into the slot (so the caller never released it) while the
// slot owned no reference. With the fix the walk's TCS row reads it as a
// call-bounded borrow, the slot retains one of its own, and each releases its
// own. (This row is the one the escape-walk half of the fix pins: with the
// lowering half alone the local's reference is stranded beside the slot's.)
// 345 + 345 = 690.
static const char* k_named_local_into_tcs = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Pick(i: int): string? => (if i mod 2 = 0 then Mk(i) else null);
  static method Step(i: int): int
    using var tcs := new TaskCompletionSource<string?>();
    var s: string? := Pick(i);
    tcs.SetResult(s);
    return (tcs.Task.Result ?? "").Length + (s ?? "").Length;
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_tcs_nullable_string_slot_10834,
           named_nullable_string_local_into_tcs_set_result_spec_30_11_28_9_v0_363) {
    const std::string source = k_named_local_into_tcs;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "690\n");
    assertNoLeak(r);
}


// Row 5 — `TrySetResult` twice with temporaries: the first wins, the second
// loses. RED on r30-c1 by a leak of both temporaries (400 allocations): the
// winner's slot never gave its reference back and the loser's was dropped.
// 345 + 200 (`a`, the winning call, counts 1 every iteration; `b` never) = 545.
static const char* k_try_twice_into_tcs = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Pick(i: int): string? => (if i mod 2 = 0 then Mk(i) else null);
  static method Step(i: int): int
    using var tcs := new TaskCompletionSource<string?>();
    var a := tcs.TrySetResult(Pick(i));
    var b := tcs.TrySetResult(Pick(i + 1));
    return (tcs.Task.Result ?? "").Length + (if a then 1 else 0) + (if b then 1 else 0);
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_tcs_nullable_string_slot_10834,
           nullable_string_try_set_result_winning_and_losing_temporaries_spec_30_11_28_9_v0_363) {
    const std::string source = k_try_twice_into_tcs;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "545\n");
    assertNoLeak(r);
}


// Row 6 — the source's task awaited from an async method. RED on r30-c1 by a
// leak of one string per call.
static const char* k_awaited_tcs = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Pick(i: int): string? => (if i mod 2 = 0 then Mk(i) else null);
  static async method Rd(t: Task<string?>): Task<int>
    var v := await t;
    return (v ?? "").Length;
  end Rd;
  static method Step(i: int): int
    using var tcs := new TaskCompletionSource<string?>();
    tcs.SetResult(Pick(i));
    return Rd(tcs.Task).Result;
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_tcs_nullable_string_slot_10834,
           nullable_string_tcs_task_awaited_spec_30_11_30_2_28_9_v0_363) {
    const std::string source = k_awaited_tcs;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "345\n");
    assertNoLeak(r);
}
