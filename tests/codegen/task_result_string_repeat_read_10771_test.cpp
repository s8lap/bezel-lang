// #10771 (§30.3 / §28.9, v0.361): a `Task<string>`'s `.Result` read is
// REPEATABLE, and `Task.FromResult` of a by-value `string` parameter stores a
// value that stays alive.
//
// THE RULE. §30.3: "Reading `Result` on a completed `Task<T>`" yields the value
// each time (the `OwningTask<T>` sibling is the one whose second read raises)
// — so a read hands the READER a reference of its OWN and leaves the task's
// reference alone. §28.9: a runtime-managed value "is not reclaimed while any
// live location refers to it", and the task's result slot is such a location:
// it holds a reference of its own, given back at the task's teardown.
//
// WHAT EACH ROW PINS.
//   * Row 1 — the issue's own repro: reading `t.Result` TWICE from an async
//     `Task<string>`. RED on r30-c1 by a heap-use-after-free (the first read
//     consumed the task's reference; the second read met freed memory).
//   * Row 2 — the issue's other repro: `Task.FromResult(<by-value string
//     param>)` and then reading `.Result` twice. RED on r30-c1 by a
//     heap-use-after-free (the runtime stored the borrowed parameter BARE, so
//     the value died with the caller's frame).
//   * Row 3 — `Task.FromResult(<local>)` read twice: the same read discipline
//     with a source the caller owns.
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LSan), 200 iterations, and
// the arithmetic the program fixes.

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
}

std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

}  // namespace

// Row 1 — the issue's repro: an async `Task<string>` read TWICE.
//
// sum over i in 0..<200 of len(str(i)) + "x", read twice: the lengths are
// 2 (i < 10), 3 (i < 100) and 4 (i < 200), so the sum is
// 10*2 + 90*3 + 100*4 = 690, twice over = 1380.
static const char* k_async_task_result_read_twice = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static async method MkT(i: int): Task<string>
    await Task.Delay(0);
    return Mk(i);
  end MkT;
  static method Step(i: int): int
    var acc := 0;
    var t := MkT(i);
    acc := acc + Use(t.Result) + Use(t.Result);
    return acc;
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

// Row 2 — the issue's other repro: `Task.FromResult` of a by-VALUE `string`
// PARAMETER (a borrow, §28.3), read twice. The parameter's value dies with
// the caller's frame unless the task's slot holds a reference of its own.
//
// The sum is the same 690, read twice = 1380.
static const char* k_from_result_of_a_param_read_twice = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static method FromP(a: string): Task<string> => Task.FromResult(a);
  static method Step(i: int): int
    var acc := 0;
    var t := FromP(Mk(i));
    acc := acc + Use(t.Result) + Use(t.Result);
    return acc;
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

// Row 3 — `Task.FromResult` of a LOCAL the caller owns, read twice. The
// caller's reference stays the caller's; the task's slot holds one of its own
// and gives it back at the task's teardown. 690 read twice = 1380.
static const char* k_from_result_of_a_local_read_twice = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do
      var v: string := Mk(i);
      var t := Task.FromResult(v);
      tot := tot + Use(t.Result) + Use(t.Result);
    end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           async_task_string_result_read_twice_yields_the_value_each_time_spec_30_3_28_9_v0_361) {
    const std::string source = k_async_task_result_read_twice;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1380\n");
    assertNoLeak(r);
}

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           from_result_of_a_by_value_string_param_read_twice_spec_30_3_28_9_v0_361) {
    const std::string source = k_from_result_of_a_param_read_twice;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1380\n");
    assertNoLeak(r);
}

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           from_result_of_a_local_read_twice_spec_30_3_28_9_v0_361) {
    const std::string source = k_from_result_of_a_local_read_twice;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1380\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// Row 4 — fix-forward of #10771: an async `Task<string>` may RETURN A STORAGE
// READ.
//
// §28.9 (*Accessor faces are uniform across type kinds*): a property read is
// a LEND for every declared type — "a getter never transfers a reclamation
// obligation to its reader" — and §30.5's Pattern-A rules (and the #4285 /
// #6306 rejection that implements them) are about a CLASS-typed result, not a
// runtime-managed one. So `return xs[0];` and `return k.V;` are ordinary
// returns in an async `Task<string>` method, and they COMPILE.
//
// The slot then holds the value as a lend, so the slot takes a reference of
// its OWN (the runtime's bz_task_str_result_prepare) and the task gives it
// back at its teardown — the value stays alive for the readers.
//
// The result is read TWICE (the repeatability of §30.3) and the values are
// the ones the storage held: "1x" (2), "2x" (2), "3x" (2) → 2+2+2+2 = 8.
// ---------------------------------------------------------------------------
static const char* k_async_task_string_storage_read_return = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class K
  private _f: string;
  public constructor() _f := "init"; end constructor;
  public method Put(x: string) _f := x; end Put;
  public property V: string => _f;
end K;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static async method FromIndex(xs: Array<string>): Task<string>
    return xs[0];
  end FromIndex;
  static async method FromMember(k: K): Task<string>
    return k.V;
  end FromMember;
  static method Use(x: string): int => x.Length;
  public static method Main(): int
    var xs: Array<string> := [Mk(1), Mk(2)];
    using var k := new K();
    k.Put(Mk(3));
    var a := Program.FromIndex(xs).Result;
    var b := Program.FromIndex(xs).Result;
    var c := Program.FromMember(k).Result;
    var d := Program.FromMember(k).Result;
    Console.WriteLine(Use(a) + Use(b) + Use(c) + Use(d));
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           async_task_string_may_return_a_storage_read_spec_28_9_30_3_v0_361) {
    const std::string source = k_async_task_string_storage_read_return;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "8\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// Rows 5 and 6 — fix-forward of #10771: a `TaskCompletionSource<string>`'s
// `SetResult` / `TrySetResult` and TWO `.Result` reads.
//
// §30.3: the read is repeatable and yields the value each time; §28.9: the
// value is held while referenced. So the completion source's inner task holds
// a reference of its OWN (the runtime's bz_tcs_try_set_result_str arms the
// string-element release thunk on it) and each read hands the reader a
// reference of its OWN. The references the reads hand out are given back by
// the READER; the slot's own by the task's teardown — so nothing is stranded.
//
// WHY TWO READS AND NOT ONE. The ONE-read shape was the reviewer's leak
// report (the rejected fix-forward left the inner task's slot reference-less,
// so a single read's own reference was the only one: 7290 B / 400
// allocations). That shape is GREEN on the base — the base's `.Result` read
// was a CONSUMING read of a slot that owned no reference, and the producer's
// reference happened to survive it — and a program that is green on both arms
// is not a gtest row (docs/ops/lane-contract.md item 7). The TWO-read shape
// is the same TCS path with the read discipline §30.3 demands, and it is RED
// on the base: the base's first read CONSUMED the slot's reference, so the
// second read met freed memory (a heap-use-after-free). It is RED on the
// rejected fix-forward too (the leak). The one-read shape is kept as a
// corpus candidate (see the handback) and measured there.
//
// The values are "0x" .. "199x": 10 of length 2, 90 of length 3, 100 of
// length 4 → 10*2 + 90*3 + 100*4 = 690, read twice = 1380.
// ---------------------------------------------------------------------------
static const char* k_tcs_string_set_result_read_twice = R"BZL(
module P;
import System;
import System.Threading;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do
      using var src := new TaskCompletionSource<string>();
      src.SetResult(Mk(i));
      tot := tot + Use(src.Task.Result) + Use(src.Task.Result);
    end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

static const char* k_tcs_string_try_set_result_read_twice = R"BZL(
module P;
import System;
import System.Threading;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do
      using var src := new TaskCompletionSource<string>();
      src.TrySetResult(Mk(i));
      tot := tot + Use(src.Task.Result) + Use(src.Task.Result);
    end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           tcs_string_set_result_then_two_reads_spec_30_3_28_9_v0_362) {
    const std::string source = k_tcs_string_set_result_read_twice;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1380\n");
    assertNoLeak(r);
}

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           tcs_string_try_set_result_then_two_reads_spec_30_3_28_9_v0_362) {
    const std::string source = k_tcs_string_try_set_result_read_twice;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1380\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// Row 7 — fix-forward of #10771: an async `Task<string>` that returns a LOCAL
// BY NAME, read TWICE.
//
// §28.9 (*Held while referenced*): the task's result slot holds a reference of
// its OWN — given back at the task's teardown — and every read hands the
// reader a reference of its OWN (§30.3). So the returned local's single +1 is
// the SLOT's: the local is escaped (the escape walk releases it nowhere), so
// the slot takes that reference rather than minting a second one. Minting one
// as well stranded the local's +1 — one leaked string per call (MEASURED:
// 7290 B / 400 allocations over 200 iterations).
//
// The values are "0x" .. "199x" → 690, read twice = 1380.
// ---------------------------------------------------------------------------
static const char* k_async_task_string_local_return_read_twice = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static async method Loc(i: int): Task<string>
    var s := Mk(i);
    return s;
  end Loc;
  static method Step(i: int): int
    var acc := 0;
    var t := Loc(i);
    acc := acc + Use(t.Result) + Use(t.Result);
    return acc;
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           async_task_string_local_return_read_twice_spec_28_9_30_3_v0_362) {
    const std::string source = k_async_task_string_local_return_read_twice;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1380\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// Row 8 — fix-forward of #10771: the AWAIT of a `Task<string>`.
//
// §30.5 (producer-side): a `Task<T>` for a `string` is "produced as today; no
// ownership obligation crosses the await boundary" — the awaited result is "a
// value or shared-immutable reference". So the await takes a reference of its
// OWN (the task's slot reference is given back at the task's teardown, so the
// await must hold the value alive past it) and hands THAT reference to its
// consumer, which releases it at its scope end. Treating the awaited value as
// a plain borrow instead stranded the await's own reference — one leaked
// string per await (MEASURED: 7290 B / 400 allocations over 200 iterations).
//
// The values are "0x" .. "199x" → 690.
// ---------------------------------------------------------------------------
static const char* k_await_task_string_read_once = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static async method Src(i: int): Task<string>
    var s := Mk(i);
    return s;
  end Src;
  static async method H(i: int): Task<int>
    var s := await Src(i);
    return Use(s);
  end H;
  static method Step(i: int): int
    return H(i).Result;
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           await_task_string_takes_a_reference_of_its_own_spec_30_5_28_9_v0_362) {
    const std::string source = k_await_task_string_read_once;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// Row 9 — fix-forward of #10771: the AWAIT of a `Task<string>` whose producer
// RETURNED A STORAGE READ.
//
// §28.9 (*Accessor faces are uniform*): `return k.V;` lends the field's value —
// the producer's task holds no reference of its own to transfer, so the slot
// takes one of its OWN (the runtime's bz_task_str_result_prepare) and gives it
// back at the task's teardown. The await then takes a reference of its own and
// hands it to its consumer.
//
// A task-side disposer armed on the LEND's behalf instead gave back a
// reference the slot never owned — "refcount over-release (string)", the
// runtime's abort (MEASURED: on the base this shape aborted with rc 134;
// on the rejected fix-forward it did not even compile, the #4285 / #6306
// rejection).
//
// The values are "0x" .. "199x" → 690, read twice = 1380.
// ---------------------------------------------------------------------------
static const char* k_await_task_string_lend_read_twice = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class K
  private _f: string;
  public constructor() _f := "init"; end constructor;
  public method Put(x: string) _f := x; end Put;
  public property V: string => _f;
end K;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static async method Src(k: K): Task<string>
    return k.V;
  end Src;
  static async method H(k: K): Task<string>
    var s := await Src(k);
    return s;
  end H;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do
      using var k := new K();
      k.Put(Mk(i));
      var t := H(k);
      tot := tot + Use(t.Result) + Use(t.Result);
    end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           await_task_string_lend_read_twice_spec_28_9_30_5_v0_362) {
    const std::string source = k_await_task_string_lend_read_twice;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1380\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// Rows 10-14 — `TaskCompletionSource<string>.SetResult` / `TrySetResult`: which
// reference the inner task's slot takes, and what a LOSING call gives back.
//
// The rule is `Task.FromResult`'s (row 2 / row 3): a +1 PRODUCER operand hands
// its reference to the slot (and a losing call gives it back, since nobody
// else holds it); every other operand — a NAMED local, a by-value parameter, a
// field or property read — is a call-bounded lend: its owner keeps its
// reference, a winning call's slot retains one of its own, and a losing call
// releases nothing (§28.3, §28.9, §30.11, v0.363).
// ---------------------------------------------------------------------------

// Row 10 — a LOSING `TrySetResult` of a NAMED string local that an earlier
// winning call already handed to the same source.
//
// §30.11 (stdlib §6.6): `TrySetResult` returns `false` when the source is
// already terminal, and the operand is NOT stored. A non-`owned` operand is a
// lend (§28.3): the caller's local keeps its own reference and is still
// readable afterwards (§28.9 *Held while referenced*). So the losing call
// releases nothing; the winning call's slot holds a reference of its own.
//
// RED on r30-c1 (heap-use-after-free: the slot held the local's pointer BARE
// and the first `.Result` read consumed the local's reference) and RED on the
// rejected fix-forward 857c93b09 (heap-use-after-free: the losing call
// released the local's reference, review rev-m49 round 2).
// 690 three times over (two reads and the local) = 2070.
static const char* k_tcs_losing_try_same_local = R"BZL(
module P;
import System;
import System.Threading;
public class K
  private _f: string;
  public constructor() _f := "init"; end constructor;
  public method Put(x: string) _f := x; end Put;
  public property V: string => _f;
end K;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do
      var s := Mk(i);
      using var src := new TaskCompletionSource<string>();
      var won := src.TrySetResult(s);
      var lost := src.TrySetResult(s);
      if won and not lost then tot := tot + Use(src.Task.Result) + Use(src.Task.Result) + Use(s); end if;
    end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           tcs_string_losing_try_set_result_of_the_same_named_local_spec_30_11_28_9_v0_363) {
    const std::string source = k_tcs_losing_try_same_local;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2070\n");
    assertNoLeak(r);
}

// Row 11 — two NAMED string locals; the second `TrySetResult` LOSES and its
// operand is used afterwards. The loser's local keeps its own reference
// (§28.3, §28.9) and releases it at its scope end; the call touches nothing.
//
// RED on r30-c1 (a leak: the call was a conservative escape of both locals,
// so neither scope-end release was armed — 7600 B / 400 allocations) and RED
// on 857c93b09 (heap-use-after-free: the losing call released `s2`).
// 690 (the winner) + 200 * len("<i+1000>x") = 690 + 1000 = 1690.
static const char* k_tcs_losing_try_other_local = R"BZL(
module P;
import System;
import System.Threading;
public class K
  private _f: string;
  public constructor() _f := "init"; end constructor;
  public method Put(x: string) _f := x; end Put;
  public property V: string => _f;
end K;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do
      var s := Mk(i);
      var s2 := Mk(i + 1000);
      using var src := new TaskCompletionSource<string>();
      var won := src.TrySetResult(s);
      var lost := src.TrySetResult(s2);
      if won and not lost then tot := tot + Use(src.Task.Result) + Use(s2); end if;
    end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           tcs_string_losing_try_set_result_of_another_named_local_spec_30_11_28_9_v0_363) {
    const std::string source = k_tcs_losing_try_other_local;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1690\n");
    assertNoLeak(r);
}

// Row 12 — `SetResult` of a by-VALUE `string` PARAMETER (a borrow, §28.3),
// read twice. The inner task's slot must hold a reference of its OWN: the
// parameter's reference is the caller's, and it is released when the caller's
// argument temporary dies.
//
// RED on r30-c1 (heap-use-after-free) and on 857c93b09 (the slot took over a
// reference the parameter never owned — the review's c05_tcs_param, a
// heap-use-after-free on both). 690 read twice = 1380.
static const char* k_tcs_set_result_of_a_param = R"BZL(
module P;
import System;
import System.Threading;
public class K
  private _f: string;
  public constructor() _f := "init"; end constructor;
  public method Put(x: string) _f := x; end Put;
  public property V: string => _f;
end K;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static method Set(src: TaskCompletionSource<string>, s: string)
    src.SetResult(s);
  end Set;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do
      using var src := new TaskCompletionSource<string>();
      Set(src, Mk(i));
      tot := tot + Use(src.Task.Result) + Use(src.Task.Result);
    end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           tcs_string_set_result_of_a_by_value_param_read_twice_spec_30_11_28_9_v0_363) {
    const std::string source = k_tcs_set_result_of_a_param;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1380\n");
    assertNoLeak(r);
}

// Row 13 — `SetResult` of a PROPERTY READ (a lend, §28.9 *Accessor faces are
// uniform*), read twice. The slot retains a reference of its own; the
// object's field keeps its own.
//
// RED on r30-c1 (heap-use-after-free). 690 read twice = 1380.
static const char* k_tcs_set_result_of_a_property_read = R"BZL(
module P;
import System;
import System.Threading;
public class K
  private _f: string;
  public constructor() _f := "init"; end constructor;
  public method Put(x: string) _f := x; end Put;
  public property V: string => _f;
end K;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do
      using var k := new K();
      k.Put(Mk(i));
      using var src := new TaskCompletionSource<string>();
      src.SetResult(k.V);
      tot := tot + Use(src.Task.Result) + Use(src.Task.Result);
    end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           tcs_string_set_result_of_a_property_read_read_twice_spec_30_11_28_9_v0_363) {
    const std::string source = k_tcs_set_result_of_a_property_read;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1380\n");
    assertNoLeak(r);
}

// Row 14 — a LOSING `TrySetResult` of a +1 PRODUCER rvalue (`Mk(i + 1000)`).
// Nobody else holds that reference (the call site does not release a builtin
// call's argument), so the losing call gives it back — the runtime-managed
// twin of §30.11's "the implementation disposes `result` before returning".
//
// RED on r30-c1 (a leak: the loser's string was dropped — 7600 B / 400
// allocations). 690 (the winner, read once).
static const char* k_tcs_losing_try_of_a_producer = R"BZL(
module P;
import System;
import System.Threading;
public class K
  private _f: string;
  public constructor() _f := "init"; end constructor;
  public method Put(x: string) _f := x; end Put;
  public property V: string => _f;
end K;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do
      using var src := new TaskCompletionSource<string>();
      var won := src.TrySetResult(Mk(i));
      var lost := src.TrySetResult(Mk(i + 1000));
      if won and not lost then tot := tot + Use(src.Task.Result); end if;
    end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           tcs_string_losing_try_set_result_of_a_producer_is_given_back_spec_30_11_28_9_v0_363) {
    const std::string source = k_tcs_losing_try_of_a_producer;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "690\n");
    assertNoLeak(r);
}

// Row 15 — `SetResult` of a NAMED local the method then RETURNS. The local's
// reference goes to the caller with the return (§28.3); the inner task's
// slot holds one of its OWN. A slot that took the local's reference over
// (instead of retaining one) would share a single reference between the
// caller and the slot — the two releases would over-release it.
//
// RED on r30-c1 ("refcount over-release (string)", the runtime's abort: the
// slot held the pointer BARE and the `.Result` read consumed the reference
// the caller also releases). 690 twice = 1380.
static const char* k_tcs_set_result_then_return_the_local = R"BZL(
module P;
import System;
import System.Threading;
public class K
  private _f: string;
  public constructor() _f := "init"; end constructor;
  public method Put(x: string) _f := x; end Put;
  public property V: string => _f;
end K;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static method SetRet(src: TaskCompletionSource<string>, i: int): string
    var s := Mk(i);
    src.SetResult(s);
    return s;
  end SetRet;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do
      using var src := new TaskCompletionSource<string>();
      var r := SetRet(src, i);
      tot := tot + Use(r) + Use(src.Task.Result);
    end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_task_result_string_repeat_read_10771,
           tcs_string_set_result_of_a_local_the_method_returns_spec_30_11_28_3_28_9_v0_363) {
    const std::string source = k_tcs_set_result_then_return_the_local;
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1380\n");
    assertNoLeak(r);
}
