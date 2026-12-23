// fix #11022 (§22.4 / §27.1, v0.368): an inline `out var` in a call through a
// function value has the type of the function type's `out` parameter.
//
// THE RULES.
//   §22.4: `out var name` "declares a new variable inline. Its type is inferred
//     from the method's `out` parameter declaration".
//   §27.1: "Function types may include the parameter modifiers ... `out` ... The
//     modifier is part of the type", so the function type declares the parameter.
//   §28.9 "Held while referenced": the recipient is a local, so it holds a
//     reference of its own to a string.
//
// THE DEFECT. Sema gave the variable no type. Its slot was four bytes wide and
// every read took an `int`: a `long` or a `string` was written past the slot,
// and a `bool` printed `1`.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& members) {
    return R"BZL(
module M;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public enum Colour Red, Blue; end Colour;
public record Point(X: int, Y: int, Z: int);
public class Holder public F: (int, out string) -> bool := Program.Name; end Holder;
public class Program
  private static _sum: int := 0;
  static method Sink(n: int) _sum := _sum + n; end Sink;
  public static method Name(i: int, out x: string): bool x := $"key{i}"; return true; end Name;
)BZL" + members + R"BZL(
end Program;
)BZL";
}

// Runs under AddressSanitizer and LeakSanitizer.
void expectChecked(const std::string& members, const std::string& expected) {
    JitResult r = runAotChecked(program(members));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

}  // namespace

// §22.4, the issue's program and its table: each type is read as itself.
BEZEL_TEST(codegen_out_var_function_value_11022, each_type_is_read_as_declared) {
    expectChecked(R"BZL(
  static method B(out x: bool) x := true; end B;
  static method C(out x: char) x := 'q'; end C;
  static method U(out x: uint) x := 4000000000U; end U;
  static method F(out x: float) x := 1.5F; end F;
  static method E(out x: Colour) x := Colour.Blue; end E;
  static method L(out x: long) x := 10000000000L; end L;
  static method D(out x: decimal) x := 3.75m; end D;
  static method N(out x: int?) x := null; end N;
  static method P(out x: Point) x := new Point(4, 5, 6); end P;
  public static method Main(): int
    var b: (out bool) -> () := B; b(out var vb); Console.WriteLine(vb);
    var c: (out char) -> () := C; c(out var vc); Console.WriteLine(vc);
    var u: (out uint) -> () := U; u(out var vu); Console.WriteLine(vu);
    var f: (out float) -> () := F; f(out var vf); Console.WriteLine(vf);
    var e: (out Colour) -> () := E; e(out var ve); Console.WriteLine(ve = Colour.Blue);
    var l: (out long) -> () := L; l(out var vl); Console.WriteLine(vl);
    var d: (out decimal) -> () := D; d(out var vd); Console.WriteLine(vd);
    var n: (out int?) -> () := N; n(out var vn); Console.WriteLine(vn ?? -1);
    var p: (out Point) -> () := P; p(out var vp); Console.WriteLine(vp.X + vp.Y + vp.Z);
    return 0;
  end Main;
)BZL",
                  "True\nq\n4000000000\n1.5\nTrue\n10000000000\n3.75\n-1\n15\n");
}

// §27.1: whatever expression gives the function value. §28.9: the recipient
// owns its string and gives it back, in a repeated condition too.
BEZEL_TEST(codegen_out_var_function_value_11022, string_is_owned_by_the_recipient) {
    expectChecked(R"BZL(
  static method Get(): (int, out string) -> bool return Name; end Get;
  static method Find(i: int, f: (int, out string) -> bool): string
    if f(i, out var r) then return r; end;
    return "";
  end Find;
  static method Work(i: int, h: Holder)
    var f: (int, out string) -> bool := lambda(n: int, out x: string): bool => do x := $"lam{n}"; return true; end;
    _ := f(i, out var a); Sink(a.Length);
    _ := h.F(i, out var b); Sink(b.Length);
    _ := Get()(i, out var c); Sink(c.Length);
    var g := lambda(): int => c.Length;
    Sink(g() + Find(i, f).Length);
    var k := 0;
    while k < 3 and f(i + k, out var r) do k := k + 1; Sink(r.Length); end;
  end Work;
  public static method Main(): int
    using var h := new Holder();
    for var i in 100 ..< 300 do Work(i, h); end;
    Console.WriteLine(_sum);
    return 0;
  end Main;
)BZL",
                  "9600\n");
}

// §30, §29.3: the recipient lives across a suspension with its own width.
BEZEL_TEST(codegen_out_var_function_value_11022, long_lives_across_a_suspension) {
    expectChecked(R"BZL(
  static method Big(i: int, out x: long): bool x := 10000000000L + long(i); return true; end Big;
  static async method Go(f: (int, out long) -> bool): Task
    _ := f(1, out var a);
    var g := lambda(): long => a;
    await Task.Delay(0);
    Console.WriteLine($"{a} {g()}");
  end Go;
  static method It(f: (int, out long) -> bool): IEnumerable<long>
    _ := f(2, out var a);
    yield return 0L;
    yield return a;
  end It;
  public static method Main(): int
    Go(Big).Wait();
    for var v in It(Big) do Console.WriteLine(v); end;
    return 0;
  end Main;
)BZL",
                  "10000000001 10000000001\n0\n10000000002\n");
}

// §27.1, §28.9: a function-typed recipient is released like any other.
BEZEL_TEST(codegen_out_var_function_value_11022, function_typed_recipient) {
    expectChecked(R"BZL(
  static method Make(i: int, out x: () -> int): bool x := lambda(): int => i; return true; end Make;
  static method Work(i: int)
    var f: (int, out () -> int) -> bool := Make;
    if f(i, out var g) then Sink(g()); end;
  end Work;
  public static method Main(): int
    for var i in 0 ..< 200 do Work(i); end;
    Console.WriteLine(_sum);
    return 0;
  end Main;
)BZL",
                  "19900\n");
}

// §5.1: a `string` does not convert to `int`.
BEZEL_TEST(codegen_out_var_function_value_11022, string_recipient_is_no_int) {
    JitResult r = runAot(program(R"BZL(
  public static method Main(): int
    var f: (int, out string) -> bool := Name;
    _ := f(1, out var b);
    var n: int := b;
    return n;
  end Main;
)BZL"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the initializer for `n` has a type that is not implicitly "
           "convertible to the target type"));
}

// §22.4 "Scope is not definite assignment": the call may not have run.
BEZEL_TEST(codegen_out_var_function_value_11022, read_where_the_call_may_not_have_run) {
    JitResult r = runAot(program(R"BZL(
  static method Work(f: (int, out string) -> bool, go: bool)
    if go and f(1, out var b) then Sink(1); end;
    Console.WriteLine(b);
  end Work;
  public static method Main(): int Work(Name, false); return 0; end Main;
)BZL"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "read of unassigned local `b`"));
}
