// fix #9725, #9699 (§22.3 / §27.5 / §28.9, v0.370): a declared local that a loop pass
// hands to a `ref` or `out` parameter and then captures.
//
// THE RULES.
//   §22.3: a `ref` / `out` argument is the caller's variable.
//   §27.5: "Modifications to a captured variable inside the lambda are visible outside,
//     and vice versa".
//   §28.9: every reference is given back exactly once.
//
// THE DEFECT. From the second pass on the variable lives in its capture cell, but the
// call, lowered before the capture, still had the address of the old slot. The callee
// wrote there, and released the value it found there, while the closure read the cell.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The checked leg ran, the program exited 0 with exactly `out`, and no
// sanitizer reported anything (a report makes `ran` false).
void expectClean(const std::string& source, const std::string& out) {
    const JitResult r = runAotChecked(source);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    for (const auto& d : r.diagnostics.diagnostics())
        BEZEL_EXPECT_TRUE(d.message.find("Sanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// #9699, the issue's program. Without the fix: `0`, then heap-use-after-free.
BEZEL_TEST(captured_local_passed_by_ref_9725, issue_9699_ref_on_a_function_local_before_the_capture_spec_22_3) {
    expectClean(R"(
module M;
import System;
public class Program
public static method FillR(ref x: () -> int, n: int) x := lambda() => n; end FillR;
public static method Main(): int
  var g: () -> int := lambda() => 0;
  for var i in 0 ..< 5 do
    FillR(ref g, i); var k := lambda() => g(); Console.WriteLine(k());
  end for;
  return 0;
end Main;
end Program;
)", "0\n1\n2\n3\n4\n");
}

// #9725, the call at the top of the pass. Without the fix: heap-use-after-free.
BEZEL_TEST(captured_local_passed_by_ref_9725, issue_9725_out_on_a_string_local_before_the_capture_spec_22_3) {
    expectClean(R"(
module M;
import System;
public class Program
  public static method TryLt(out x: string, j: int, n: int): bool x := $"s{n + j}"; return j < 3; end TryLt;
  public static method Use(n: int): int
    var r := 0;
    var g := "";
    for var j in 0 ..< 3 do _ := TryLt(out g, j, n); var k := lambda() => g.Length; r := r + k(); end for;
    return r;
  end Use;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Use(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
)", "2076\n");
}

// #9725, the call in the loop condition. Without the fix: heap-use-after-free.
BEZEL_TEST(captured_local_passed_by_ref_9725, issue_9725_out_on_a_string_local_in_the_while_condition_spec_22_3) {
    expectClean(R"(
module M;
import System;
public class Program
  public static method TryLt(out x: string, j: int, n: int): bool x := $"s{n + j}"; return j < 3; end TryLt;
  public static method Use(n: int): int
    var r := 0;
    var g := "";
    var j := 0; while TryLt(out g, j, n) do var k := lambda() => g.Length; r := r + k(); j := j + 1; end while;
    return r;
  end Use;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Use(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
)", "2076\n");
}

// #9725, its comment: a standard-library `out` into a `string?`. Without the fix the
// lambda reads null and the program ends with exit code 70.
BEZEL_TEST(captured_local_passed_by_ref_9725, issue_9725_try_peek_into_a_nullable_string_local_spec_22_3) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public class Program
  static method Work(i: int)
    using var d := new Stack<string>();
    d.Push($"key{i}");
    var r: string? := null;
    var k := 0;
    while k < 2 and d.TryPeek(out r) do
      k := k + 1;
      var g := lambda(): int => r!.Length;
      d.Clear();
      d.Push($"zed{i}");
      if g() = 0 then return; end;
    end;
  end Work;
  public static method Main(): int
    for var i in 10 ..< 60 do Work(i); end;
    return 0;
  end Main;
end Program;
)", "");
}

// The iterator form. With a cell of its own per pass it was right and leaked; with one
// cell and the call left on the slot: refcount over-release.
BEZEL_TEST(captured_local_passed_by_ref_9725, iterator_out_on_a_string_local_spec_22_3_29_3) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public class C
  static method Name(out x: string, n: int) x := "item-" + n.ToString(); end Name;
  static method Gen(n: int): IEnumerable<int>
    var x := "";
    for var i in 0..<3 do
      yield return i;
      x := "";
      C.Name(out x, n + i);
      var g := lambda(): int => x.Length;
      yield return g();
    end;
  end Gen;
  public static method Main(): int
    var t := 0;
    for var r in 0..<200 do for var v in C.Gen(r) do t := t + v; end; end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)", "5076\n");
}

// The async method form. Without the fix: heap-use-after-free.
BEZEL_TEST(captured_local_passed_by_ref_9725, async_method_out_on_a_string_local_spec_22_3_30_1) {
    expectClean(R"(
module M;
import System;
import System.Threading.Tasks;
public class C
  static method Name(out x: string, n: int) x := "item-" + n.ToString(); end Name;
  static async method Run(n: int): Task<int>
    var x := ""; var t := 0;
    for var i in 0..<3 do
      await Task.Delay(0);
      x := "";
      C.Name(out x, n + i);
      var g := lambda(): int => x.Length;
      t := t + g();
    end;
    return t;
  end Run;
  public static async method Main(): Task<int>
    var t := 0;
    for var r in 0..<200 do t := t + await C.Run(r); end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)", "4476\n");
}

// A function value by `ref`: the callee calls it and replaces it. Without the fix:
// heap-use-after-free.
BEZEL_TEST(captured_local_passed_by_ref_9725, iterator_ref_on_a_function_local_spec_22_3_29_3) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public class C
  static method Mk(n: int): () -> int return lambda(): int => n; end Mk;
  static method Bump(ref x: () -> int) x := C.Mk(x() + 1); end Bump;
  static method Gen(): IEnumerable<int>
    var x := C.Mk(0);
    for var i in 0..<3 do
      x := C.Mk(x() + 1);
      C.Bump(ref x);
      var g := lambda(): int => x();
      yield return g();
    end;
  end Gen;
  public static method Main(): int
    for var v in C.Gen() do Console.WriteLine(v); end;
    return 0;
  end Main;
end C;
)", "2\n4\n6\n");
}

// ONE STATEMENT uses the variable and holds the lambda that captures it. The address was
// taken before the capture and used after it, so the callee, or the store, wrote the old
// slot. The cell now exists before the statement (Emitter::makeCellsAhead). "Base" is
// the compiler before this suite, "late" the cell made only when the lambda is lowered.

// Base: a leak. Late: heap-use-after-free.
BEZEL_TEST(captured_local_passed_by_ref_9725, iterator_ref_and_the_lambda_in_one_call_spec_22_3_27_5) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public class C
  static method Add(ref x: string, f: () -> int): int var k := f(); x := x + "a"; return k; end Add;
  static method Gen(n: int): IEnumerable<int>
    var x := "s" + n.ToString();
    for var i in 0..<3 do
      yield return x.Length;
      yield return C.Add(ref x, lambda(): int => x.Length);
    end;
  end Gen;
  public static method Main(): int
    var t := 0;
    for var r in 0..<20 do for var v in C.Gen(r) do t := t * 3 + v; t := t mod 1000003; end; end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)", "220182\n");
}

// Base: a leak. Late: heap-use-after-free.
BEZEL_TEST(captured_local_passed_by_ref_9725, async_method_ref_and_the_lambda_in_one_call_spec_22_3_27_5) {
    expectClean(R"(
module M;
import System;
import System.Threading.Tasks;
public class C
  static method Add(ref x: string, f: () -> int): int var k := f(); x := x + "a"; return k; end Add;
  static async method Run(n: int): Task<int>
    var x := "s" + n.ToString(); var t := 0;
    for var i in 0..<3 do
      await Task.Delay(0);
      t := t + x.Length;
      t := t + C.Add(ref x, lambda(): int => x.Length);
    end;
    return t;
  end Run;
  public static async method Main(): Task<int>
    var t := 0;
    for var r in 0..<20 do t := t + await C.Run(r); end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)", "420\n");
}

// No `ref` at all: the field address is taken first. Base: a leak. Late: 5 5 6.
BEZEL_TEST(captured_local_passed_by_ref_9725, iterator_field_store_from_a_lambda_over_the_record_spec_27_5) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public record P
  public property A: int;
  public constructor(a: int) A := a; end constructor;
end P;
public class C
  static method Ap(f: () -> int): int => f();
  static method Gen(n: int): IEnumerable<int>
    var x := new P(n);
    for var i in 0..<3 do
      yield return x.A;
      x.A := C.Ap(lambda(): int => x.A + 1);
    end;
  end Gen;
  public static method Main(): int
    for var v in C.Gen(5) do Console.WriteLine(v); end;
    return 0;
  end Main;
end C;
)", "5\n6\n7\n");
}

// No loop and no suspension. Base and late: the program aborts.
BEZEL_TEST(captured_local_passed_by_ref_9725, method_ref_and_the_lambda_in_one_call_spec_22_3_27_5) {
    expectClean(R"(
module M;
import System;
public class C
  static method App(ref x: string, f: () -> int): int
    x := x + "a"; return f();
  end App;
  static method Run(n: int): int
    var x := "s" + n.ToString();
    return C.App(ref x, lambda(): int => x.Length) * 100 + x.Length;
  end Run;
  public static method Main(): int
    var t := 0;
    for var i in 0..<200 do t := t + C.Run(i); end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)", "89890\n");
}

// The same over a by-value parameter: its cell owns the content, as a local's does.
// Base and late: 69690 and a leak.
BEZEL_TEST(captured_local_passed_by_ref_9725, method_ref_and_the_lambda_over_a_parameter_spec_22_3_27_5) {
    expectClean(R"(
module M;
import System;
public class C
  static method App(ref x: string, f: () -> int): int
    x := x + "a"; return f();
  end App;
  static method Run(x: string): int
    return C.App(ref x, lambda(): int => x.Length) * 100 + x.Length;
  end Run;
  public static method Main(): int
    var t := 0;
    for var i in 0..<200 do t := t + C.Run("s" + i.ToString()); end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)", "89890\n");
}

// The loop condition reads the variable, then captures it. Base and late: from the second
// pass on the read finds the old slot, heap-use-after-free.
BEZEL_TEST(captured_local_passed_by_ref_9725, while_condition_reads_then_captures_spec_27_5) {
    expectClean(R"(
module M;
import System;
public class C
  static method Ap(f: () -> int): int => f();
  static method Body(n: int): int
    var t := 0; var w := 0;
    var x := "s" + n.ToString();
    while w < 3 and x.Length > 0 and C.Ap(lambda(): int => do x := x + "a"; return x.Length; end) > 0 do
      w := w + 1;
      x := x + "b";
      t := t * 7 + x.Length;
    end;
    return t * 7 + x.Length;
  end Body;
  public static method Main(): int
    var a := 0;
    for var r in 0..<20 do a := (a * 3 + C.Body(r)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "267387\n");
}

// ---- A capture that was lowered earlier and did not run (round 4) ----
//
// §27.5 (v0.376): the variable is one storage, its slot until its cell is made and the
// cell from then on. §22.3: `ref` is "pass by reference". Before a statement that passes
// the variable by `ref` and also holds a lambda over it, the cell must exist on EVERY
// path: also on the one that skipped an earlier lambda over the same variable.

// The first lambda is in a branch that 2 of 3 calls skip. Base: the callee wrote the old
// slot and released the string that the cell also held (heap-use-after-free).
BEZEL_TEST(captured_local_passed_by_ref_9725, earlier_capture_skipped_then_ref_and_lambda_on_a_string_spec_22_3_27_5) {
    expectClean(R"(
module M;
import System;
public class C
  static method Ap(f: () -> int): int => f();
  static method Q(ref x: string, f: () -> int): int var k := f(); x := "q" + k.ToString(); return k; end Q;
  static method Body(n: int): int
    var t := 0; var x := "a" + n.ToString();
    if n mod 3 = 0 then t := C.Ap(lambda(): int => x.Length); end;
    t := t * 10 + C.Q(ref x, lambda(): int => x.Length);
    return t * 10 + x.Length;
  end Body;
  public static method Main(): int
    var a := 0;
    for var i in 0..<200 do a := (a * 3 + C.Body(i)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "642133\n");
}

// The same over an int. Base: the callee's write is lost (35974).
BEZEL_TEST(captured_local_passed_by_ref_9725, earlier_capture_skipped_then_ref_and_lambda_on_an_int_spec_22_3_27_5) {
    expectClean(R"(
module M;
import System;
public class C
  static method Ap(f: () -> int): int => f();
  static method RI(ref x: int, f: () -> int): int x := x + 1; return f(); end RI;
  static method Body(n: int): int
    var t := 0; var x := n;
    if n mod 3 = 0 then t := C.Ap(lambda(): int => x); end;
    t := t * 7 + C.RI(ref x, lambda(): int => x);
    return t * 7 + x;
  end Body;
  public static method Main(): int
    var a := 0;
    for var i in 0..<200 do a := (a * 3 + C.Body(i)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "293184\n");
}

// The variable is declared in the loop body, and the first pass skips the earlier lambda:
// the holder of that pass has never been written. Base: the callee's write is lost
// (832344). The test "holder null" without a null store at the entry reads the holder
// uninitialised: SEGV, when the caller is an async method, which leaves more than
// nulls on the stack.
BEZEL_TEST(captured_local_passed_by_ref_9725, earlier_capture_skipped_in_the_first_pass_of_the_declaring_loop_spec_27_5) {
    expectClean(R"(
module M;
import System;
import System.Threading.Tasks;
public class C
  static method Ap(f: () -> int): int => f();
  static method RI(ref x: int, f: () -> int): int x := x + 1; return f(); end RI;
  static method Body(n: int): int
    var t := 0;
    for var i in 0..<3 do
      var x := n + i;
      if (n + i) mod 3 = 1 then t := t + C.Ap(lambda(): int => x); end;
      t := t * 7 + C.RI(ref x, lambda(): int => x);
    end;
    return t;
  end Body;
  static async method Run(n: int): Task<int>
    await Task.Delay(0);
    return C.Body(n);
  end Run;
  public static async method Main(): Task<int>
    var a := 0;
    for var i in 0..<200 do a := (a * 3 + await C.Run(i)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "717397\n");
}

// A string parameter. Its cell owns its content whichever capture is lowered first: the
// callee replaces the string in it. Base, and the cell made before the statement without
// that: heap-use-after-free.
BEZEL_TEST(captured_local_passed_by_ref_9725, earlier_capture_then_ref_and_lambda_on_a_string_parameter_spec_22_3_37_8) {
    expectClean(R"(
module M;
import System;
public class C
  static method Ap(f: () -> int): int => f();
  static method RS(ref x: string, f: () -> int): int var k := f(); x := x + "a"; return k; end RS;
  static method Body(n: int, x: string): int
    var t := 0;
    if n mod 2 = 0 then t := C.Ap(lambda(): int => x.Length); end;
    t := t * 10 + C.RS(ref x, lambda(): int => x.Length);
    return t * 100 + x.Length;
  end Body;
  public static method Main(): int
    var a := 0;
    for var i in 0..<200 do a := (a * 3 + C.Body(i, "s" + i.ToString())) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "294753\n");
}

// CONTROL 1 of 2, green on the base. Red under this wrong rule: the cell is made before
// the statement only when no capture of the variable was LOWERED before (round 3). Then
// the path that skipped the earlier lambda hands the old slot to the callee, and the
// program aborts with "refcount over-release (string)".
BEZEL_TEST(captured_local_passed_by_ref_9725, control_async_earlier_capture_skipped_spec_22_3_27_5) {
    expectClean(R"(
module M;
import System;
import System.Threading.Tasks;
public class C
  static method Ap(f: () -> int): int => f();
  static method Q(ref x: string, f: () -> int): int var k := f(); x := "q" + k.ToString(); return k; end Q;
  static async method Body(n: int): Task<int>
    var t := 0; var x := "a" + n.ToString();
    await Task.Delay(0);
    if n mod 3 = 0 then t := C.Ap(lambda(): int => x.Length); end;
    t := t * 10 + C.Q(ref x, lambda(): int => x.Length);
    return t;
  end Body;
  public static async method Main(): Task<int>
    var a := 0;
    for var i in 0..<60 do a := (a * 3 + await C.Body(i)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "722404\n");
}

// CONTROL 2 of 2, green on the base: the iterator form. Red under the same wrong rule,
// with the same abort.
BEZEL_TEST(captured_local_passed_by_ref_9725, control_iterator_earlier_capture_skipped_spec_22_3_27_5) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public class C
  static method Ap(f: () -> int): int => f();
  static method Q(ref x: string, f: () -> int): int var k := f(); x := "q" + k.ToString(); return k; end Q;
  static method Gen(n: int): IEnumerable<int>
    var t := 0; var x := "a" + n.ToString();
    yield return t;
    if n mod 3 = 0 then t := C.Ap(lambda(): int => x.Length); end;
    t := t * 10 + C.Q(ref x, lambda(): int => x.Length);
    yield return t;
  end Gen;
  public static method Main(): int
    var a := 0;
    for var i in 0..<60 do for var v in C.Gen(i) do a := (a * 3 + v) mod 1000003; end; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "45223\n");
}

// A `return` that stands before the capture and runs in a later pass, while a kept closure
// holds the cell of the string local (§27.5; §37.8, v0.376). The exit gives back what the
// local's own slot holds, never the content of the cell. Sent to the cell, its release frees
// the string that the closure still reads (SEGV); base: one leaked string a call.
BEZEL_TEST(captured_local_passed_by_ref_9725, return_before_the_capture_after_a_kept_closure_spec_27_5_37_8) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public class H
  public property F: () -> int;
  public constructor() F := lambda(): int => 0; end constructor;
end H;
public class C
  static method Ap(f: () -> int): int => f();
  static method Str(n: int): string => "s" + n.ToString();
  static method US(ref x: string): int x := x + "a"; return x.Length; end US;
  static method Body(h: H, n: int): string
    var x: string := C.Str(n);
    for var j in 0..<3 do
      if (j + n) mod 3 = 1 then return C.Str(j + 50); end;
      h.F := lambda(): int => x.Length;
      _ := C.US(ref x);
    end;
    return x;
  end Body;
  public static method Main(): int
    var a := 0;
    for var r in 0..<200 do using var h := new H(); a := (a * 3 + C.Body(h, r).Length * 10 + h.F()) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "907307\n");
}

// The same exit for a function-typed local: it gives back the cell of the earlier pass
// (§37.8, v0.376). Clean on the base; red where the exit does not know a function cell.
BEZEL_TEST(captured_local_passed_by_ref_9725, return_before_the_capture_of_a_function_local_spec_27_5_37_8) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public class H
  public property F: () -> int;
  public constructor() F := lambda(): int => 0; end constructor;
end H;
public class C
  static method Ap(f: () -> int): int => f();
  static method Str(n: int): string => "s" + n.ToString();
  static method US(ref x: string): int x := x + "a"; return x.Length; end US;
  static method UF(ref x: () -> int): int x := lambda(): int => 7; return x(); end UF;
  static method Body(n: int): int
    var t := 0;
    var x: () -> int := lambda(): int => n;
    for var j in 0..<3 do
      if (j + n) mod 3 = 1 then return t + j; end;
      if C.UF(ref x) > 1000 and C.Ap(lambda(): int => x()) > 0 then t := t + 1; end;
      t := t + x();
    end;
    return t;
  end Body;
  public static method Main(): int
    var a := 0;
    for var r in 0..<200 do a := (a * 3 + C.Body(r)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "207328\n");
}

// The cell of a constructor's parameter, made ahead of a condition that stays false
// (§22.3, §37.8, v0.376). Clean on the base; red (one cell a call) where a body without a
// compiled `ensures` clause counts as one that has it. And a record's constructor, which is
// lowered into its caller without the string analysis (§28.9): red (one string a call) where a
// `ref` write takes the string from its owner there.
BEZEL_TEST(captured_local_passed_by_ref_9725, constructor_parameter_whose_capture_never_runs_spec_22_3_37_8) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public class H
  public property F: () -> int;
  public constructor() F := lambda(): int => 0; end constructor;
end H;
public class K
  public property R: int;
  public constructor(n: int)
    var t := 0;
    for var i in 0..<3 do if C.UI(ref n) > 1000 and C.Ap(lambda(): int => n) > 0 then t := t + 1; end; end;
    R := t + n;
  end constructor;
end K;
public record Q
  public property Z: int;
  public constructor(h: H, n: int)
    var x := C.Str(n); _ := C.US(ref x);
    h.F := lambda(): int => C.Ap(lambda(): int => x.Length);
    Z := n;
  end constructor;
end Q;
public class C
  public static method Ap(f: () -> int): int => f();
  public static method Str(n: int): string => "s" + n.ToString();
  public static method US(ref x: string): int x := x + "a"; return x.Length; end US;
  public static method UI(ref x: int): int x := x + 1; return x; end UI;
  public static method Main(): int
    var a := 0;
    for var r in 0..<200 do
      using var h := new H(); var q := new Q(h, r);
      a := (a * 3 + new K(r).R + q.Z + h.F()) mod 1000003;
    end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "416580\n");
}

// `_ := F(ref x, lambda(): int => x.Length)` in a branch (§22.3; §37.8, v0.376): the counted
// cell owns the string also where the escape analysis decides nothing about the lambda. Base:
// "refcount over-release (string)".
BEZEL_TEST(captured_local_passed_by_ref_9725, ref_beside_a_lambda_in_a_discarded_call_spec_22_3_37_8) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public class H
  public property F: () -> int;
  public constructor() F := lambda(): int => 0; end constructor;
end H;
public class C
  static method Ap(f: () -> int): int => f();
  static method Str(n: int): string => "s" + n.ToString();
  static method US(ref x: string): int x := x + "a"; return x.Length; end US;
  static method RS(ref x: string, f: () -> int): int var k := f(); x := x + "a"; return k + f(); end RS;
  static method Body(n: int): string
    var x := C.Str(n);
    if n mod 4 = 3 then _ := C.RS(ref x, lambda(): int => x.Length); end;
    return x;
  end Body;
  public static method Main(): int
    var a := 0;
    for var r in 0..<200 do a := (a * 3 + C.Body(r).Length) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "148494\n");
}

// §22.16: an `ensures` clause reads the parameter as the body left it, also when the body
// gave the parameter's cell back (`Body`), and the cell that owns a `string` goes back after
// the clause (`Text`; §37.8, v0.376). Base: SEGV in the clause. `Never`: the cell is made, and
// the capture in the loop does not run.
BEZEL_TEST(captured_local_passed_by_ref_9725, ensures_clause_reads_a_captured_parameter_spec_22_16_27_5) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
public class H
  public property F: () -> int;
  public constructor() F := lambda(): int => 0; end constructor;
end H;
public class C
  static method Ap(f: () -> int): int => f();
  static method Str(n: int): string => "s" + n.ToString();
  static method US(ref x: string): int x := x + "a"; return x.Length; end US;
  static method UI(ref x: int): int x := x + 1; return x; end UI;
  static method Body(n: int): int
    ensures(n > 0)

    var t := 0;
    t := C.UI(ref n) + C.Ap(lambda(): int => n);
    return t;
  end Body;
  static method Text(p: string): int
    ensures(p.Length < 100)

    var t := 0;
    t := p.Length + C.Ap(lambda(): int => p.Length);
    return t;
  end Text;
  static method Never(n: int): int
    ensures(result = n)

    var t := 0;
    for var i in 0..<2 do if C.UI(ref n) > 1000 and C.Ap(lambda(): int => n) > 0 then t := t + 1; end; end;
    return n + t;
  end Never;
  public static method Main(): int
    var a := 0;
    for var r in 0..<200 do var p := C.Str(r); a := (a * 3 + C.Body(r) + C.Text(p) + C.Never(r)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "831796\n");
}

// A block setter's body is lowered twice, inlined at the assignment and as its own function
// for the interface call (§23.3), and in both the cell of the `out` local owns the string
// (§22.3; §37.8, v0.376). Clean on the base; red (cell and string leak) where one of
// the two lowerings counts the cell without its string. `T`: the setter's own function keeps no
// reference to a string that a local borrows from `value` (§28.9).
BEZEL_TEST(captured_local_passed_by_ref_9725, out_local_kept_through_two_lambdas_in_a_setter_spec_22_3_23_3_37_8) {
    expectClean(R"(
module M;
import System;
public interface IV
  property V: int get; set; end V;
  property T: string get; set; end T;
end IV;
public class K: IV
  public property R: int;
  public property F: () -> int := lambda(): int => 0;
  public property S: string := "";
  public constructor(n: int) R := n; end constructor;
  public property T: string
   get => S;
   set => do var s: string := "i"; if R mod 2 = 0 then s := value; end; S := s; end;
  end T;
  public property V: int
   get => R;
   set => do
    var x: string; _ := C.OS(out x, R);
    F := lambda(): int => C.Ap(lambda(): int => x.Length);
   end;
  end V;
end K;
public class C
  public static method Ap(f: () -> int): int => f();
  public static method OS(out x: string, n: int): bool x := "s" + n.ToString(); return true; end OS;
  public static method Str(n: int): string => "s" + n.ToString();
  static method Set(v: IV) v.V := 1; v.T := C.Str(v.V); end Set;
  public static method Main(): int
    var a := 0;
    for var r in 0..<200 do
      var k := new K(r mod 20);
      C.Set(k); a := a + k.F() + k.S.Length;
      k.V := 1; a := a + k.F();
    end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "1350\n");
}

}  // namespace
