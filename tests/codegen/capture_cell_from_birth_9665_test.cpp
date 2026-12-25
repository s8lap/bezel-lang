// fix #9665 (§27.5 / §22.3 / §37.8, v0.376): the cell of a captured variable is made once
// in the variable's life, and the holder of the cell is null from the variable's birth on.
//
// THE RULES.
//   §27.5: "Captured variables are heap-allocated in a closure object", "Modifications to a
//     captured variable inside the lambda are visible outside, and vice versa". A variable
//     declared in a loop's body is a new variable for each pass of THAT loop, and one
//     variable for the passes of a loop inside it.
//   §22.3: `ref` is "pass by reference".
//   §37.8: every reference is given back exactly once.
//
// THE DEFECT. A variable declared in a loop body got a fresh cell at every run of its
// first capture. In an inner loop that is a new cell, seeded from the old slot, for each
// inner pass: what a closure or a `ref` callee had written was lost, and a string was
// read after it had been released.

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

// The value and the memory, not the leak (AddressSanitizer on, LeakSanitizer off).
void expectRightAndNoMemoryError(const std::string& source, const std::string& out) {
    const JitResult r = bezel::test::runAotCheckedLenient(source);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    for (const auto& d : r.diagnostics.diagnostics())
        BEZEL_EXPECT_TRUE(d.message.find("Sanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// #9665, the issue's program. Base: heap-use-after-free in the closure.
BEZEL_TEST(capture_cell_from_birth_9665, issue_9665_string_written_and_captured_in_the_inner_loop_spec_27_5) {
    expectClean(R"(
module M;
import System;
public class Program
  public static method Use(s0: string, n: int): () -> int
    var f: () -> int := lambda() => 0;
    for var k in 0 ..< 2 do
      var s := s0;
      for var i in 0 ..< n do
        s := "ab" + (i * 1000 + k).ToString();
        var prev := f;
        f := lambda() => prev() + s.Length;
      end for;
    end for;
    return f;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use("zz" + j.ToString(), 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)", "7200\n");
}

// An int that the closure writes in the inner loop and the outer pass reads after it.
// Base: every inner pass wrote its own cell (a wrong value).
BEZEL_TEST(capture_cell_from_birth_9665, int_written_by_a_closure_in_the_inner_loop_spec_27_5) {
    expectClean(R"(
module M;
import System;
public class Program
  public static method Ap(f: () -> int): int => f();
  public static method Use(n: int): int
    var t := 0;
    for var k in 0 ..< 2 do
      var s := n + k;
      for var i in 0 ..< 3 do
        t := t + Ap(lambda(): int => do s := s + 1; return s; end);
      end for;
      t := t * 10 + s;
    end for;
    return t;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do total := (total * 3 + Use(j)) mod 1000003; end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)", "590245\n");
}

// The statement that passes the string by `ref` beside a lambda runs in the last pass
// only. In the other passes no cell is made, and the string is still in the variable's
// slot at the end of the pass. Base: heap-use-after-free in the pass that runs it. With
// the cell made before the statement and no release for a pass without a cell (rounds 3
// and 4): 4 leaked allocations in each call.
BEZEL_TEST(capture_cell_from_birth_9665, string_by_ref_beside_a_lambda_in_one_pass_only_spec_22_3_37_8) {
    expectClean(R"(
module M;
import System;
public class C
  static method RS(ref x: string, f: () -> int): int var k := f(); x := x + "a"; return k; end RS;
  static method Body(n: int): int
    var t := 0;
    for var i in 0..<3 do
      var x: string := "s" + n.ToString();
      if i = 2 then t := t * 7 + C.RS(ref x, lambda(): int => x.Length); end;
      t := (t * 7 + x.Length) mod 100003;
    end;
    return t;
  end Body;
  public static method Main(): int
    var a := 0;
    for var r in 0..<100 do a := (a * 3 + C.Body(r)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "899189\n");
}

// CONTROL 1 of 2, green on the base. Red under this wrong rule: before a statement that
// passes the variable by `ref` beside a lambda over it, a variable declared in a loop
// body gets a FRESH cell (round 4). In the inner loop that is a new cell from the old
// slot at every pass, and the string that the callee replaced is read after its release.
BEZEL_TEST(capture_cell_from_birth_9665, control_string_by_ref_beside_a_lambda_in_the_inner_loop_spec_22_3_27_5) {
    expectClean(R"(
module M;
import System;
public class C
  static method Ap(f: () -> int): int => f();
  static method IncS(ref x: string): int x := x + "a"; return x.Length; end IncS;
  static method Body(n: int): int
    var t := 0;
    for var i in 0..<2 do
      var x: string := "abcd" + n.ToString();
      for var j in 0..<3 do
        if C.IncS(ref x) > 7 and C.Ap(lambda(): int => x.Length) > 0 then break; end;
      end;
      t := t * 100 + x.Length;
    end;
    return t;
  end Body;
  public static method Main(): int
    var a := 0;
    for var r in 0..<100 do a := (a * 3 + C.Body(r)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "658772\n");
}

// CONTROL 2 of 2, right on the base (with the leak that it also has now, so the lenient
// oracle). Red under this wrong rule: the holder of a case-arm variable lives in the
// frame of an iterator across the passes and is not nulled where the arm binds the
// variable (rounds 1 to 4). The second pass then finds the first pass's cell, and what
// the kept closure reads is overwritten (a wrong value).
BEZEL_TEST(capture_cell_from_birth_9665, control_case_arm_variable_of_each_pass_has_its_own_cell_spec_27_5) {
    expectRightAndNoMemoryError(R"(
module M;
import System;
import System.Collections.Generic;
public choice Cz
  Nil, Num(v: int), Txt(s: string);
end Cz;
public class H
  public F: () -> int := lambda(): int => 0;
end H;
public class C
  static method Ap(f: () -> int): int => f();
  static method Body(h: H, n: int): IEnumerable<int>
    var t := 0;
    for var i in 0..<3 do
      var z := Cz.Txt("s" + (n + i).ToString());
      case z of Txt(var x) => do
        yield return 1;
        if i = 0 then h.F := lambda(): int => do x := x + "a"; return x.Length; end; end;
        t := t * 3 + C.Ap(lambda(): int => x.Length);
        t := t * 3 + x.Length;
      end, _ => t := 1 end;
    end;
    t := t * 3 + h.F();
    t := t * 3 + h.F();
    yield return t;
  end Body;
  public static method Main(): int
    var a := 0;
    for var r in 0..<40 do
      using var h := new H();
      for var v in C.Body(h, r * 7) do a := (a * 3 + v) mod 1000003; end;
    end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "924139\n");
}

// ---- Round 6: the string of an inline `out` variable ----

// §22.4 (v0.376): "`out var name` declares a new variable inline"; §37.8: one release
// for each reference. The cell of a captured inline `out` string owns the string, as the
// cell of a declared local does. Base: right value, 400 leaked allocations. Round 5 (the
// environment's destructor released the string while the variable lived):
// heap-use-after-free at the read after the statement.
BEZEL_TEST(capture_cell_from_birth_9665, inline_out_string_written_again_beside_a_lambda_spec_22_4_37_8) {
    expectClean(R"(
module M;
import System;
public class C
  static method PQ(out x: string?, n: int): bool x := "o" + n.ToString(); return true; end PQ;
  static method SetQ(out x: string?, n: int, f: () -> int): int x := "o" + n.ToString(); return f(); end SetQ;
  static method Body(n: int): int
    var t := 0;
    _ := C.PQ(out var x, n);
    t := t * 3 + C.SetQ(out x, n, lambda(): int => (x ?? "").Length);
    t := t * 3 + (x ?? "").Length;
    return t;
  end Body;
  public static method Main(): int
    var a := 0;
    for var r in 0..<200 do a := (a * 3 + C.Body(r)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "327276\n");
}

// The slot of an inline `out` variable gives its reference up where the cell takes it
// over: the next run of the declaring call releases what it finds in the slot. Base:
// right value, 400 leaked allocations. Round 5: "refcount over-release (string)".
BEZEL_TEST(capture_cell_from_birth_9665, inline_out_string_reassigned_then_by_ref_in_an_inner_loop_spec_22_4_37_8) {
    expectClean(R"(
module M;
import System;
public class C
  static method P(out x: string, n: int): bool x := "lit"; return true; end P;
  static method Str(n: int): string => "s" + n.ToString();
  static method RWS(ref x: string, f: () -> int): int var k := f(); x := x + "a"; return k; end RWS;
  static method Body(n: int): int
    var t := 0;
    for var i in 0..<3 do
      _ := C.P(out var x, n);
      x := C.Str(n + i);
      for var j in 0..<2 do
        if j = 1 then t := t * 3 + C.RWS(ref x, lambda(): int => x.Length); end;
      end;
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
)", "533346\n");
}

// A string local declared without an initializer, returned by name in front of its capture
// (§27.5; §37.8, v0.376). Clean on the base; heap-use-after-free where the return hands over
// a reference that the cell's owner gives back as well.
BEZEL_TEST(capture_cell_from_birth_9665, string_without_initializer_returned_before_its_capture_spec_27_5_37_8) {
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
  static method Body(n: int): string
    var t := 0;
    var x: string;
    x := C.Str(n);
    if n mod 3 <> 2 then return x; end;
    t := t + C.Ap(lambda(): int => x.Length);
    return C.Str(t);
  end Body;
  public static method Main(): int
    var a := 0;
    for var r in 0..<200 do a := (a * 3 + C.Body(r).Length) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "986168\n");
}

// An array of strings that is returned before its capture on one path and is
// written again in a loop on the other. The slots and the cell each own one
// reference of every element, and the frame gives both back.
// Without the fix: the elements leak.
BEZEL_TEST(capture_cell_from_birth_9665, inline_array_of_strings_returned_before_its_capture_spec_27_5_28_9) {
    expectClean(R"(
module M;
import System;
public class C
  public static method Ap(f: () -> int): int => f();
  public static method Str(n: int): string => "s" + n.ToString();
  public static method Both(x: [2]string, f: () -> int): int return x[0].Length + x[1].Length * 2 + f(); end Both;
  static method Early(n: int, x: [2]string): int
    var t := 0;
    for var i in 0..<3 do
      if i = 2 and n mod 2 = 0 then return t; end;
      x := [C.Str(n + i), x[0]];
      t := t * 3 + C.Both(x, lambda(): int => x[1].Length);
    end;
    return t + x[0].Length;
  end Early;
  static method Never(n: int): int
    var x: [2]string := [C.Str(n), C.Str(n * 7)];
    if n < 0 then return C.Ap(lambda(): int => x[0].Length); end;
    return x[1].Length;
  end Never;
  public static method Main(): int
    var a := 0;
    for var r in 0..<200 do a := (a * 3 + C.Early(r, [C.Str(r), "k"]) + C.Never(r)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "609706\n");
}

// The `value` of a setter that is inlined into an async method, with a capture
// that runs in every second call only. Without the fix: SEGV, the read goes
// through a holder that no path has set.
BEZEL_TEST(capture_cell_from_birth_9665, setter_value_whose_capture_is_skipped_in_an_async_method_spec_23_3_27_5) {
    expectClean(R"(
module M;
import System;
import System.Threading.Tasks;
public class K
  public property R: int; public property N: int;
  public constructor(n: int) N := n; R := 0; end constructor;
  public property V: [2]int
   get => [N, N + 1];
   set => do
    var n := N; var t := 0;
    if n mod 2 = 0 then t := C.Ap(lambda(): int => value[0] + value[1]); end;
    value[0] := n + 7;
    R := t + value[0] * 2 + value[1];
   end;
  end V;
end K;
public class C
  public static method Ap(f: () -> int): int => f();
  static async method Run(n: int): Task<int>
    var k := new K(n); k.V := [n, n + 1];
    return k.R;
  end Run;
  public static async method Main(): Task<int>
    var a := 0;
    for var r in 0..<200 do a := (a * 3 + await C.Run(r)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "5284\n");
}

// The same `value`, captured in a loop of the setter's body on one path. The
// binding store of `value` is redirected to the cell with the other uses then.
// Without the fix: SEGV on the path without the capture.
BEZEL_TEST(capture_cell_from_birth_9665, setter_value_captured_in_a_loop_on_one_path_in_an_async_method_spec_23_3_27_5) {
    expectRightAndNoMemoryError(R"(
module M;
import System;
import System.Threading.Tasks;
public class K
  public property R: int; public property N: int;
  public constructor(n: int) N := n; R := 0; end constructor;
  public property V: [2]int
   get => [N, N + 1];
   set => do
    var n := N; var t := 0;
    if n mod 2 = 0 then
      for var i in 0..<3 do t := t * 2 + C.Ap(lambda(): int => value[0] + value[1]); value[1] := t; end;
    end;
    value[0] := n + 7;
    R := t + value[0] * 2 + value[1];
   end;
  end V;
end K;
public class C
  public static method Ap(f: () -> int): int => f();
  static async method Param(n: int): Task<int>
    var k := new K(n); k.V := [n, n + 1];
    return k.R;
  end Param;
  public static async method Main(): Task<int>
    var a := 0;
    for var r in 1..<200 do a := (a * 3 + await C.Param(r)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "779443\n");
}

// A local of a setter that is inlined into an async method, with the capture
// on one path. Without the fix: SEGV on the other path.
BEZEL_TEST(capture_cell_from_birth_9665, setter_local_whose_capture_is_skipped_in_an_async_method_spec_23_3_27_5) {
    expectClean(R"(
module M;
import System;
import System.Threading.Tasks;
public class K
  public property R: int; public property N: int;
  public constructor(n: int) N := n; R := 0; end constructor;
  public property L: int
   get => N;
   set => do
    var y := value + 1; var t := 0;
    if N mod 2 = 0 then t := C.Ap(lambda(): int => y); end;
    y := y + 3;
    R := t + y;
   end;
  end L;
end K;
public class C
  public static method Ap(f: () -> int): int => f();
  static async method Local(n: int): Task<int>
    var k := new K(n); k.L := n;
    return k.R;
  end Local;
  public static async method Main(): Task<int>
    var a := 0;
    for var r in 1..<200 do a := (a * 3 + await C.Local(r)) mod 1000003; end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)", "778288\n");
}

// An `ensures` clause reads an array of strings after the disposals of the
// body. Without the fix: SEGV, the elements are released and null.
BEZEL_TEST(capture_cell_from_birth_9665, ensures_reads_an_inline_array_of_strings_parameter_spec_22_16_28_9) {
    const JitResult r = bezel::test::runAotCheckedContracts(R"(
module M;
import System;
public class C
  public static method Ap(f: () -> int): int => f();
  static method Plain(p: [2]string): int
    ensures(result = p[1].Length)

    return p[1].Length;
  end Plain;
  static method Some(p: [2]string, n: int): int
    ensures(result = p[1].Length)

    if n mod 2 = 0 then return C.Ap(lambda(): int => p[1].Length); end;
    p[1] := p[1] + "w";
    return p[1].Length;
  end Some;
  public static method Main(): int
    var a := 0;
    for var r in 0..<200 do a := a + C.Plain(["a", "b" + r.ToString()]) + C.Some(["a", "b" + r.ToString()], r); end;
    Console.WriteLine(a);
    return 0;
  end Main;
end C;
)");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1480\n");
}

}  // namespace
