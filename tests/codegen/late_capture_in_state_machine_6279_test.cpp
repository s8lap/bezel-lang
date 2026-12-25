// fix #6279, #9763, #3466 (§27.5 / §28.9 / §29.3 / §29.7 / §30.1, v0.369): a variable
// of an async or iterator body whose capture site comes AFTER a suspension in the
// text and runs again before it, in a loop.
//
// THE RULES.
//   §27.5: "Captured variables are heap-allocated in a closure object",
//     "Modifications to a captured variable inside the lambda are visible outside,
//     and vice versa".
//   §29.3 / §30.1: the body suspends and resumes; its variables keep their values.
//   §29.7: an enumeration that is abandoned gives back what its open scopes own.
//
// THE DEFECT. The holder of the capture cell was made at the capture site, so a
// suspension lowered before that did not save it. Each pass then made a new cell from
// the old slot, and what the closure had written was lost or freed twice.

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

// #6279, the issue's program, 50 times: a capture after an await in a loop. Base: 2 for
// 4, and the cell of each pass leaks. A single run could pass there, because a delay
// that has already ended does not suspend.
BEZEL_TEST(late_capture_in_state_machine_6279, issue_6279_local_written_in_a_loop_after_an_await_spec_27_5) {
    expectClean(R"(
module M;
import System.Threading.Tasks;
public class Program
  static async method Run(): Task<int>
    var b := 1;
    for var j in 0..<3 do
      await Task.Delay(0);
      var f := lambda() => do b := b + 1; return b; end;
      _ := f();
    end;
    return b;
  end Run;
  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0..<50 do t := t + await Run(); end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)", "200\n");
}

// #3466, its parameter program: the last closure is kept and read after the task has
// ended. Base: 20100, and it leaks.
BEZEL_TEST(late_capture_in_state_machine_6279, issue_3466_parameter_captured_in_a_loop_after_an_await_spec_27_5) {
    expectClean(R"(
module M;
type Fn := (int, int) -> int;
public class Box
  public F: Fn := lambda(x: int, y: int) => 0;
end Box;
public class C
  public static async method Fill(box: Box, k: int): Task
    for var j in 0..<3 do
      await Task.Delay(1);
      box.F := lambda(x: int, y: int) => k;
      k := k + 1;
    end for;
    await Task.Delay(0);
  end Fill;
  public static async method Main(): Task<int>
    var total := 0;
    for var i in 0..<200 do
      using var box: Box := new Box();
      await Fill(box, i);
      total := total + box.F(5, 2);
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end C;
)", "20500\n");
}

// #3466, its local program. Base: 0 1 0 1 1, and it leaks.
BEZEL_TEST(late_capture_in_state_machine_6279, issue_3466_local_captured_after_a_yield_in_a_loop_spec_29_3) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
public class Program
  static method Gen(): IEnumerable<int>
    var x := 0;
    for var i in 0..<2 do
      yield return x;
      var g := lambda() => do x := x + 1; return x; end;
      yield return g();
    end;
    yield return x;
  end Gen;
  public static method Main(): int
    for var v in Gen() do Console.WriteLine(v); end for;
    return 0;
  end Main;
end Program;
)", "0\n1\n1\n2\n2\n");
}

// #9763, an inline out var that the pass awaits and reads before the capture. Base:
// heap-use-after-free.
BEZEL_TEST(late_capture_in_state_machine_6279, issue_9763_out_var_read_after_an_await_in_the_pass_spec_22_4) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class Holder
  public F: () -> int := lambda(): int => 0;
end Holder;
public class Nd
  public N: int;
  public constructor(n: int) N := n; end constructor;
end Nd;
public class C
  public static method Mk(n: int): () -> int return lambda(): int => n; end Mk;
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  static async method Run(n: int): Task<int>
    FreshS(out var g, n);
    var s := 0;
    for var j in 0..<3 do await Task.Delay(0); s := s + g.Length; var k := lambda(): int => do g := g + "x"; return g.Length; end; s := s + k(); end;
    return s + g.Length;
  end Run;
  public static async method Main(): Task<int>
    var sum := 0;
    for var i in 0..<200 do sum := sum + await Run(i); end;
    Console.WriteLine(sum); return 0;
  end Main;
end C;
)", "7230\n");
}

// The iterator form. Base: heap-use-after-free.
BEZEL_TEST(late_capture_in_state_machine_6279, issue_9763_out_var_read_after_a_yield_in_the_pass_spec_22_4) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class Holder
  public F: () -> int := lambda(): int => 0;
end Holder;
public class Nd
  public N: int;
  public constructor(n: int) N := n; end constructor;
end Nd;
public class C
  public static method Mk(n: int): () -> int return lambda(): int => n; end Mk;
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  static method Gen(n: int): IEnumerable<int>
    FreshS(out var g, n);
    for var j in 0..<3 do yield return g.Length; var k := lambda(): int => do g := g + "x"; return g.Length; end; yield return k(); end;
    yield return g.Length;
  end Gen;
  public static method Main(): int
    var sum := 0;
    for var i in 0..<200 do for var v in Gen(i) do sum := sum + v; end; end;
    Console.WriteLine(sum); return 0;
  end Main;
end C;
)", "7230\n");
}

// A function value that the closure replaces; the consumer stops at the third element.
// Base: heap-use-after-free.
BEZEL_TEST(late_capture_in_state_machine_6279, function_local_replaced_by_the_closure_then_abandoned_spec_28_9) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  static method Fill(out g: () -> int, i: int)
    g := lambda() => i + 7;
  end Fill;
  public static Total: int := 0;
  static method Gen(n: int): IEnumerable<int>
    var f := Mk(n);
    for var i in 0..<3 do
      yield return f();
      var g := lambda() => do f := Mk(f()); return f(); end;
      yield return g();
    end;
  end Gen;
  static method Run(n: int): int
    var t := 0;
    var c := 0;
    for var v in Gen(n) do t := t + v; c := c + 1; if c = 3 then break; end; end for;
    return t;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0..<200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); Console.WriteLine(Total);
    return 0;
  end Main;
end Program;
)", "60700\n0\n");
}

// The consumer calls the kept closure between two elements, and the body writes too:
// a resume must not bring the saved value back. Base: 81756, and it leaks.
BEZEL_TEST(late_capture_in_state_machine_6279, closure_writes_while_the_iterator_is_suspended_spec_27_5) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class Holder
  public F: () -> int := lambda(): int => 0;
end Holder;
public class Nd
  public N: int;
  public constructor(n: int) N := n; end constructor;
end Nd;
public class C
  public static method Mk(n: int): () -> int return lambda(): int => n; end Mk;
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  static method Gen(h: Holder): IEnumerable<int>
    var x := 1;
    for var i in 0..<3 do
      yield return x;
      h.F := lambda(): int => do x := x * 2; return x; end;
      x := x + 1;
      yield return x;
    end;
    yield return x;
  end Gen;
  public static method Main(): int
    var t := 0;
    for var r in 0..<200 do
      using var h := new Holder();
      for var v in Gen(h) do t := (t * 3 + v) mod 100003; t := (t * 3 + h.F()) mod 100003; end;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)", "76032\n");
}

// The same from another task, across an await. Base: a wrong sum, and it leaks.
BEZEL_TEST(late_capture_in_state_machine_6279, closure_writes_while_the_task_is_suspended_spec_27_5) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class Holder
  public F: () -> int := lambda(): int => 0;
end Holder;
public class Nd
  public N: int;
  public constructor(n: int) N := n; end constructor;
end Nd;
public class C
  public static method Mk(n: int): () -> int return lambda(): int => n; end Mk;
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  static async method Poke(h: Holder): Task<int>
    await Task.Delay(0);
    return h.F();
  end Poke;
  static async method Run(h: Holder): Task<int>
    var x := 1; var s := 0;
    for var i in 0..<3 do
      _ := await Poke(h);
      s := s * 3 + x;
      h.F := lambda(): int => do x := x * 2; return x; end;
      x := x + 1;
      _ := await Poke(h);
      s := s * 3 + x;
    end;
    return s;
  end Run;
  public static async method Main(): Task<int>
    var t := 0;
    for var r in 0..<200 do
      using var h := new Holder();
      t := (t * 3 + await Run(h)) mod 100003;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)", "37589\n");
}

// Abandoned at the suspension BEFORE the capture site, in a later pass: the frame gives
// the counted cell back there too. Base: 400, and it leaks.
BEZEL_TEST(late_capture_in_state_machine_6279, int_cell_released_at_a_suspension_before_the_capture_spec_29_7) {
    expectClean(R"(
module P;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  static method Fill(out g: () -> int, i: int)
    g := lambda() => i + 7;
  end Fill;
  public static Total: int := 0;
  static method Gen(n: int): IEnumerable<int>
    var x := 0;
    for var i in 0..<3 do
      yield return x;
      var g := lambda() => do x := x + 1; return x; end;
      yield return g();
    end;
  end Gen;
  static method Run(n: int): int
    var t := 0;
    var c := 0;
    for var v in Gen(n) do t := t + v; c := c + 1; if c = 4 then break; end; end for;
    return t;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0..<200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); Console.WriteLine(Total);
    return 0;
  end Main;
end Program;
)", "800\n0\n");
}

// The loop never ends by itself and nothing suspends after the capture site. Base: does
// not end, because the write is lost at the yield.
BEZEL_TEST(late_capture_in_state_machine_6279, function_parameter_abandoned_with_no_suspension_after_the_capture_spec_29_7) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class Holder
  public F: () -> int := lambda(): int => 0;
end Holder;
public class Nd
  public N: int;
  public constructor(n: int) N := n; end constructor;
end Nd;
public class C
  public static method Mk(n: int): () -> int return lambda(): int => n; end Mk;
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  static method Gen(f: () -> int): IEnumerable<int>
    while true do
      yield return f();
      var g := lambda(): int => do f := Mk(f() + 1); return f(); end;
      _ := g();
    end;
  end Gen;
  public static method Main(): int
    var t := 0;
    for var r in 0..<200 do
      for var v in Gen(Mk(r)) do t := t + v; if v >= r + 3 then break; end; end;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)", "80800\n");
}

// The same for a local, beside an int one. Base: heap-use-after-free.
BEZEL_TEST(late_capture_in_state_machine_6279, function_local_abandoned_with_no_suspension_after_the_capture_spec_29_7) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class Holder
  public F: () -> int := lambda(): int => 0;
end Holder;
public class Nd
  public N: int;
  public constructor(n: int) N := n; end constructor;
end Nd;
public class C
  public static method Mk(n: int): () -> int return lambda(): int => n; end Mk;
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  static method Gen(n: int): IEnumerable<int>
    var f := Mk(n);
    var k := n;
    while true do
      yield return f() + k;
      var g := lambda(): int => do f := Mk(f() + 1); k := k + 1; return f(); end;
      _ := g();
    end;
  end Gen;
  public static method Main(): int
    var t := 0;
    for var r in 0..<200 do
      for var v in Gen(r) do t := t + v; if v >= 2 * r + 6 then break; end; end;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)", "161600\n");
}

// An exception ends the scope after a suspension that did not know the cell: the scope
// end empties both fields. Base: leaks; without that, a double release.
BEZEL_TEST(late_capture_in_state_machine_6279, out_function_thrown_past_a_suspension_before_the_capture_spec_28_9) {
    expectClean(R"(
module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class Holder
  public F: () -> int := lambda(): int => 0;
end Holder;
public class Nd
  public N: int;
  public constructor(n: int) N := n; end constructor;
end Nd;
public class C
  public static method Mk(n: int): () -> int return lambda(): int => n; end Mk;
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  static method MkO(out f: () -> int, n: int) f := Mk(n); end MkO;
  static async method Gen(n: int): IAsyncEnumerable<int>
    MkO(out var f, n);
    for var i in 0..<3 do
      await Task.Delay(0);
      yield return i;
      var g := lambda(): int => do f := Mk(f() + 1); return f(); end;
      _ := g();
      if i = 1 then throw new InvalidOperationException("t"); end;
    end;
  end Gen;
  public static async method Main(): Task<int>
    var t := 0;
    for var r in 0..<50 do
      try
        await for var v in Gen(r) do t := t + v; end;
      catch
        InvalidOperationException => t := t + 100;
      end;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)", "5050\n");
}

// A string that a kept closure writes, captured below a `return` in a loop that awaits
// (§27.5, §37.8, v0.376). Base: the pass after the capture read the string through the old
// slot, heap-use-after-free. So did a cell that is counted but not made by one closure only.
// The clean oracle since round 6 (rounds 4 and 5: the value and the memory only): the
// `return` is lowered before the capture, and it gives the cell back as every exit of the
// declaring scope does; before, the cells of the calls that end there leaked.
BEZEL_TEST(late_capture_in_state_machine_6279, kept_closure_writes_a_string_captured_below_a_return_in_an_awaiting_loop_spec_27_5_37_8) {
    expectClean(R"(
module M;
import System;
import System.Threading.Tasks;
public class H
  public F: () -> int := lambda(): int => 0;
end H;
public class C
  public static async method Poke(h: H): Task<int>
    await Task.Delay(0);
    return h.F();
  end Poke;
  static async method Body(h: H, n: int): Task<int>
    var t := n;
    var x1: string := "s" + (n + 2).ToString();
    var w := 0;
    while w < 3 do
      var i0 := w; w := w + 1;
      await Task.Delay(0);
      x1 := "s" + n.ToString();
      if (i0 + n) mod 3 = 1 then return t; end;
      if (i0 + n) mod 2 = 0 then
        x1 := x1 + "a";
        h.F := lambda(): int => do x1 := x1 + "a"; return x1.Length; end;
      end;
    end;
    t := (t * 7 + x1.Length) mod 100003;
    return t;
  end Body;
  static async method Run(r: int): Task<int>
    using var h := new H();
    var s := await C.Body(h, r);
    return (s * 3 + h.F()) mod 100003;
  end Run;
  public static async method Main(): Task<int>
    var a := 0;
    for var r in 0..<24 do a := (a * 3 + await C.Run(r)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "812497\n");
}

// CONTROL, right and clean on the base: a `return` that is lowered before the statement
// whose cell is made ahead (§27.5; §37.8, v0.376: one release for each reference), and
// taken in the pass after that statement ran. Red under the rule of rounds 3 to 5 (the
// cell is made before the statement and only the exits lowered after the capture give it
// back): one leaked cell a call. Every exit of the declaring scope asks the holder now,
// wherever it is lowered.
BEZEL_TEST(late_capture_in_state_machine_6279, control_return_lowered_before_the_statement_that_makes_the_cell_spec_27_5_37_8) {
    expectClean(R"(
module M;
import System;
import System.Threading.Tasks;
public class C
  static method Ap(f: () -> int): int => f();
  static method Str(n: int): string => "s" + n.ToString();
  static method US(ref x: string): int x := x + "a"; return x.Length; end US;
  static async method Body(n: int): Task<int>
    var t := 0;
    var x: string := C.Str(n);
    for var j in 0..<3 do
      await Task.Delay(0);
      if j = 1 then return t + x.Length; end;
      if C.US(ref x) > 1000 and C.Ap(lambda(): int => x.Length) > 0 then t := t + 1; end;
    end;
    return t + x.Length;
  end Body;
  public static async method Main(): Task<int>
    var a := 0;
    for var r in 0..<200 do a := (a * 3 + await C.Body(r)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "748813\n");
}

// An enumeration abandoned in the scope of a string local that a local lambda captures and a
// `ref` callee writes (§29.7; §37.8, v0.376): the frame gives the cell back with its string.
// Clean on the base; red (the string leaks) where the teardown only frees the cell.
BEZEL_TEST(late_capture_in_state_machine_6279, string_written_by_a_ref_callee_then_abandoned_spec_29_7_37_8) {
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
  static method RW(ref x: string, f: () -> int): int var k := f(); x := x + "a"; return k; end RW;
  static method Body(n: int): IEnumerable<int>
    for var i in 0..<2 do
      var x: string := C.Str(n + i);
      var g: () -> int := lambda(): int => x.Length;
      yield return C.RW(ref x, g) * 10 + g();
    end;
  end Body;
  public static method Main(): int
    var a := 0;
    for var r in 0..<200 do for var q in C.Body(r) do a := (a * 3 + q) mod 1000003; if r mod 2 = 0 then break; end; end; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "729131\n");
}

}  // namespace
