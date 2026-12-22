// fix #10925 (§22.4 / §29.3 / §30, v0.366): the variable that an inline
// `out var` declares keeps its value across an `await` and a `yield return`,
// whatever its type and wherever the call stands.
//
// THE RULES.
//   §22.4: `out var name` "declares a new variable inline", whose scope is "the
//     enclosing block, from the call onward": a local like any other.
//   §29.3: "The compiler translates the body into the equivalent state-machine
//     implementation": the activation that resumes past a `yield return` sees
//     the locals of the body.
//   §30: "The compiler transforms an async method's body into a state machine
//     that suspends and resumes at each `await`."
//
// THE DEFECT. The state-machine frame reserved a pointer-wide field for every
// inline recipient, and only a string, a function value, an `out using var`
// recipient and a narrow captured recipient used it. A recipient of any other
// type stayed in a stack slot of one activation, so the next activation read
// whatever that slot held: 0 for the issue's program.
//
// Each form row runs one body as an async method, as an iterator and as an async
// lambda. The recipient is a record of three ints, wider than a pointer.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string replaceAll(std::string text, const std::string& from,
                       const std::string& to) {
    for (std::size_t at = 0; (at = text.find(from, at)) != std::string::npos;
         at += to.size())
        text.replace(at, from.size(), to);
    return text;
}

// The three bodies of `body`, where `SUSPEND` stands for the suspension. `i`
// is the body's parameter. `Smash` overwrites the dead stack of an activation.
std::string program(const std::string& body) {
    const std::string awaiting = replaceAll(body, "SUSPEND", "await Task.Delay(0);");
    const std::string yielding = replaceAll(body, "SUSPEND", "yield return 0;");
    return R"BZL(
module M;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public record Pt(X: int, Y: int, Z: int);
public record Named(Name: string, N: int);
public class Built
  public constructor(i: int, out p: Pt) p := new Pt(i, i * 2, i * 3); end constructor;
end Built;
public class Maker
  public method Try(i: int, out p: Pt): bool p := new Pt(i, i * 2, i * 3); return true; end Try;
end Maker;
public class Program
  private static readonly _maker: Maker := new Maker();
  public static method Make(i: int, out p: Pt): bool p := new Pt(i, i * 2, i * 3); return true; end Make;
  public static method Count(i: int, out p: Pt): int p := new Pt(i, i * 2, i * 3); return 1; end Count;
  public static method Store<T>(v: T, out x: T): bool x := v; return true; end Store;
  public static method Name(i: int, out n: Named): bool n := new Named($"name{i}", i); return true; end Name;
  public static method Twice(i: int, out x: int): bool x := i * 2; return true; end Twice;
  public static method Same(b: bool): bool => b;
  public static method Print(p: Pt) Console.WriteLine($"{p.X},{p.Y},{p.Z}"); end Print;
  public static method Smash(n: int): long
    var a := long(n) + 123456789L; var b := a * 3L; var c := b + a;
    if n > 0 then return Smash(n - 1) + c; end;
    return c;
  end Smash;
  public static async method Awaiting(i: int): Task<int>
)BZL" + awaiting + R"BZL(
    return 0;
  end Awaiting;
  public static method Yielding(i: int): IEnumerable<int>
    yield return 0;
)BZL" + yielding + R"BZL(
  end Yielding;
  public static method Lambda(): (int) -> Task<int> => async lambda(i: int) => do
)BZL" + awaiting + R"BZL(
    return 0;
  end;
  public static async method Main(): Task<int>
    _ := await Awaiting(5);
    for var q in Yielding(6) do Smash(20); end;
    _ := await Lambda()(7);
    return 0;
  end Main;
end Program;
)BZL";
}

const char* kThreePoints = "5,10,15\n6,12,18\n7,14,21\n";

void expectPoints(const std::string& body) {
    JitResult r = runAot(program(body));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(kThreePoints));
}

// The rows below that need their own bodies: `body` is one async method.
std::string asyncProgram(const std::string& members) {
    return R"BZL(
module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public enum Colour Red, Green, Blue; end Colour;
public record Pt(X: int, Y: int, Z: int);
public record Named(Name: string, N: int);
public class Program
)BZL" + members + R"BZL(
end Program;
)BZL";
}

}  // namespace

// The issue's program.
BEZEL_TEST(codegen_out_var_value_suspend_10925, issue_repro_try_parse_in_if) {
    JitResult r = runAot(R"BZL(
module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class C
  public static async method Step(i: int): Task<int>
    if int.TryParse("42", out var b) then
      await Task.Delay(0);
      return b;
    end;
    return -1;
  end Step;
  public static async method Main(): Task<int>
    Console.WriteLine(await Step(5));
    return 0;
  end Main;
end C;
)BZL");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("42\n"));
}

// ---- One row per position of the call --------------------------------------

BEZEL_TEST(codegen_out_var_value_suspend_10925, call_statement) {
    expectPoints(R"BZL(
_ := Make(i, out var b); SUSPEND Print(b);
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, if_condition) {
    expectPoints(R"BZL(
if Make(i, out var b) then SUSPEND Print(b); end;
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, elif_condition) {
    expectPoints(R"BZL(
if i > 100 then Print(new Pt(0, 0, 0)); elif Make(i, out var b) then SUSPEND Print(b); end;
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, and_operand) {
    expectPoints(R"BZL(
if i > 0 and Make(i, out var b) then SUSPEND Print(b); end;
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, while_condition) {
    expectPoints(R"BZL(
var n := 0;
while n < 1 and Make(i, out var b) do n := n + 1; SUSPEND Print(b); end;
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, case_guard) {
    expectPoints(R"BZL(
case i of
  0 => Print(new Pt(0, 0, 0)),
  _ when Make(i, out var b) => do SUSPEND Print(b); end,
  _ => Print(new Pt(1, 1, 1))
end;
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, case_scrutinee) {
    expectPoints(R"BZL(
case Make(i, out var b) of
  true => do SUSPEND Print(b); end,
  _ => Print(new Pt(1, 1, 1))
end;
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, nested_call) {
    expectPoints(R"BZL(
_ := Same(Same(Make(i, out var b))); SUSPEND Print(b);
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, for_bound) {
    expectPoints(R"BZL(
for var j in 0 ..< Count(i, out var b) do SUSPEND Print(b); end;
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, conditional_expression) {
    expectPoints(R"BZL(
var k := (if Make(i, out var b) then 1 else 0); SUSPEND Print(b);
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, constructor_argument) {
    expectPoints(R"BZL(
using var built := new Built(i, out var b); SUSPEND Print(b);
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, null_conditional_call) {
    expectPoints(R"BZL(
var m: Maker? := _maker; _ := m?.Try(i, out var b); SUSPEND Print(b);
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, generic_callee) {
    expectPoints(R"BZL(
_ := Store<Pt>(new Pt(i, i * 2, i * 3), out var b); SUSPEND Print(b);
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, try_body) {
    expectPoints(R"BZL(
try _ := Make(i, out var b); SUSPEND Print(b); finally Console.Write(""); end;
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, loop_body) {
    expectPoints(R"BZL(
for var j in i .. i do _ := Make(j, out var b); SUSPEND SUSPEND Print(b); end;
)BZL");
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, captured_after_the_suspension) {
    expectPoints(R"BZL(
_ := Make(i, out var b); var next := 555; SUSPEND
var show := lambda() => Print(b); SUSPEND show();
if next <> 555 then Console.WriteLine("neighbour"); end;
)BZL");
}

// ---- The recipient's type --------------------------------------------------

BEZEL_TEST(codegen_out_var_value_suspend_10925, every_value_type_by_generic_callee) {
    JitResult r = runAot(asyncProgram(R"BZL(
  public static method Store<T>(v: T, out x: T): bool x := v; return true; end Store;
  public static async method Main(): Task<int>
    var row: [3]int := [1, 2, 3];
    _ := Store<int>(7, out var i);
    _ := Store<long>(10000000000L, out var l);
    _ := Store<double>(2.5, out var d);
    _ := Store<bool>(true, out var t);
    _ := Store<decimal>(0.25m, out var m);
    _ := Store<Colour>(Colour.Blue, out var c);
    _ := Store<[3]int>(row, out var a);
    _ := Store<long?>(20000000000L, out var n);
    _ := Store<Named>(new Named("ada", 36), out var r);
    await Task.Delay(0);
    Console.WriteLine($"{i} {l} {d} {t} {m}");
    Console.WriteLine($"{c = Colour.Blue} {a[0]}{a[1]}{a[2]} {n ?? 0L} {r.Name}{r.N}");
    return 0;
  end Main;
)BZL"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    std::string("7 10000000000 2.5 True 0.25\n"
                                "True 123 20000000000 ada36\n"));
}

// stdlib §4.8, §4.11: the recipient takes the collection's element type.
BEZEL_TEST(codegen_out_var_value_suspend_10925, builtin_collection_try_methods) {
    JitResult r = runAot(asyncProgram(R"BZL(
  public static async method Main(): Task<int>
    var points := new Dictionary<string, Pt>();
    points["a"] := new Pt(5, 10, 15);
    var ages := new Stack<long>();
    ages.Push(10000000000L);
    if points.TryGetValue("a", out var p) and ages.TryPop(out var age) then
      await Task.Delay(0);
      Console.WriteLine($"{p.X},{p.Y},{p.Z} {age}");
    end;
    return 0;
  end Main;
)BZL"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5,10,15 10000000000\n"));
}

// ---- The other bodies ------------------------------------------------------

BEZEL_TEST(codegen_out_var_value_suspend_10925, expression_bodied_async_lambda) {
    JitResult r = runAot(asyncProgram(R"BZL(
  public static method Make(i: int, out p: Pt): bool p := new Pt(i, i * 2, i * 3); return true; end Make;
  public static async method Yes(): Task<bool> await Task.Delay(0); return true; end Yes;
  public static async method Main(): Task<int>
    var f := async lambda(i: int) => (if Make(i, out var b) and await Yes() then $"{b.X},{b.Y},{b.Z}" else "no");
    Console.WriteLine(await f(5));
    return 0;
  end Main;
)BZL"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5,10,15\n"));
}

BEZEL_TEST(codegen_out_var_value_suspend_10925, async_iterator) {
    JitResult r = runAot(asyncProgram(R"BZL(
  public static method Make(i: int, out p: Pt): bool p := new Pt(i, i * 2, i * 3); return true; end Make;
  public static async method Points(i: int): IAsyncEnumerable<string>
    _ := Make(i, out var b);
    await Task.Delay(0);
    yield return $"{b.X},{b.Y},{b.Z}";
    yield return $"{b.Z},{b.Y},{b.X}";
  end Points;
  public static async method Main(): Task<int>
    await for var s in Points(5) do Console.WriteLine(s); end;
    return 0;
  end Main;
)BZL"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5,10,15\n15,10,5\n"));
}

// ---- A call through a function value ---------------------------------------

// §22.4, §27.1: sema gives this recipient no type (#11022). The slot takes the
// fallback type, which is right for an `int`.
BEZEL_TEST(codegen_out_var_value_suspend_10925, function_value_call) {
    JitResult r = runAot(program(R"BZL(
var f: (int, out int) -> bool := Twice;
_ := f(i, out var b); SUSPEND Console.WriteLine(b);
)BZL"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("10\n12\n14\n"));
}

// Boundary control, green before #10925: it is red when a recipient without a
// type gets no frame field, because the holder of its capture cell (§27.5) is
// then null in the next activation.
BEZEL_TEST(codegen_out_var_value_suspend_10925,
           function_value_call_with_a_captured_recipient) {
    JitResult r = runAot(program(R"BZL(
var f: (int, out int) -> bool := Twice;
_ := f(i, out var b);
var g := lambda(): int => b;
SUSPEND Console.WriteLine($"{b} {g()}");
)BZL"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("10 10\n12 12\n14 14\n"));
}

// ---- Released once, and read by an abandoned iterator ----------------------

// §27.5, §28.9: the captured string and the captured record each keep one cell
// across the suspensions of every pass, and the body gives both back.
BEZEL_TEST(codegen_out_var_value_suspend_10925, captured_in_a_loop_without_leak) {
    JitResult r = runAotChecked(asyncProgram(R"BZL(
  public static method Make(i: int, out p: Pt): bool p := new Pt(i, i * 2, i * 3); return true; end Make;
  public static method Name(i: int, out s: string): bool s := $"name{i}"; return true; end Name;
  public static async method Main(): Task<int>
    var sum := 0;
    for var j in 0 ..< 50 do
      if Name(j, out var s) and Make(j, out var p) then
        await Task.Delay(0);
        var f := lambda() => $"{s}:{p.X},{p.Y},{p.Z}";
        await Task.Delay(0);
        sum := sum + f().Length;
        if j mod 7 = 0 then continue; end;
        _ := Name(j + 1, out s);
        await Task.Delay(0);
        sum := sum + f().Length;
      end;
    end;
    Console.WriteLine(sum);
    return 0;
  end Main;
)BZL"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1358\n"));
}

// §29.7: `break` disposes the enumerator, whose `finally` reads the recipient
// that the frame holds, before and after the capture.
BEZEL_TEST(codegen_out_var_value_suspend_10925, finally_of_an_abandoned_iterator) {
    JitResult r = runAotChecked(asyncProgram(R"BZL(
  public static method Make(i: int, out p: Pt): bool p := new Pt(i, i * 2, i * 3); return true; end Make;
  public static method Gen(i: int): IEnumerable<int>
    _ := Make(i, out var p);
    _ := Make(i + 1, out var q);
    try
      yield return 1;
      var f := lambda() => q.Z;
      yield return f();
    finally
      Console.WriteLine($"{p.X},{p.Y},{p.Z} {q.X},{q.Y},{q.Z}");
    end;
  end Gen;
  public static method Main(): int
    for var v in Gen(5) do break; end;
    for var v in Gen(6) do end;
    return 0;
  end Main;
)BZL"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    std::string("5,10,15 6,12,18\n6,12,18 7,14,21\n"));
}
