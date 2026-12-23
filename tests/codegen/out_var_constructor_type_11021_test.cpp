// fix #11021 (§22.4 / §22.6 / §14.1, v0.368): an inline `out var` in a
// constructor call has the type of the parameter that it binds, in the
// constructor that is called, at the type that is constructed.
//
// THE RULES.
//   §22.4: `out var name` "declares a new variable inline. Its type is inferred
//     from the method's `out` parameter declaration".
//   §22.6: the other arguments choose the constructor. "Overloads that differ in
//     the out parameter's type remain legal; when the inline form's inference is
//     ambiguous between them, disambiguate by pre-declaring a typed local".
//   §14.1: `Gw<long>` substitutes `long` for the class's type parameter.
//
// THE DEFECT. The variable took the declared type of the parameter of the first
// constructor with as many parameters: `T` for a generic class, and another
// constructor's type for an overloaded one. Its slot had that width, and its
// reads that type.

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
public record Point(X: int, Y: int, Z: int);
public class Gw<T>
  public constructor(v: T, out x: T) x := v; end constructor;
end Gw;
public class Maybe<T>
  public constructor(v: T, out x: T?) x := v; end constructor;
end Maybe;
public class Ov
  public constructor(out x: bool, n: int) x := n > 0; end constructor;
  public constructor(out x: long, s: string) x := 10000000000L; end constructor;
  public constructor(out x: string, d: double) x := $"d{d}"; end constructor;
end Ov;
public class Tried
  public Ok: bool;
  public constructor(i: int, out x: string?) x := $"key{i}"; Ok := i mod 4 < 3; end constructor;
end Tried;
public class Program
  private static _sum: int := 0;
  static method Sink(n: int) _sum := _sum + n; end Sink;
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

// §14.1, the issue's first program at each width: `T` is the type argument.
BEZEL_TEST(codegen_out_var_constructor_type_11021, generic_class_reads_its_type_argument) {
    expectChecked(R"BZL(
  public static method Main(): int
    using var l := new Gw<long>(10000000000L, out var vl); Console.WriteLine(vl);
    using var b := new Gw<bool>(true, out var vb); Console.WriteLine(vb);
    using var d := new Gw<decimal>(3.75m, out var vd); Console.WriteLine(vd);
    using var s := new Gw<string>("text", out var vs); Console.WriteLine(vs);
    using var n := new Gw<int?>(null, out var vn); Console.WriteLine(vn ?? -1);
    using var p := new Gw<Point>(new Point(4, 5, 6), out var vp); Console.WriteLine(vp.X + vp.Y + vp.Z);
    using var m := new Maybe<long>(10000000000L, out var vm); Console.WriteLine(vm ?? 0L);
    using var t: Gw<long> := new(20000000000L, out var vt); Console.WriteLine(vt);
    return 0;
  end Main;
)BZL",
                  "10000000000\nTrue\n3.75\ntext\n-1\n15\n10000000000\n20000000000\n");
}

// §22.6, the issue's second program: the other argument chooses. §28.9: the
// `string` belongs to the recipient, which gives it back.
BEZEL_TEST(codegen_out_var_constructor_type_11021, overload_is_chosen_by_the_other_arguments) {
    expectChecked(R"BZL(
  static method Work(i: int)
    using var a := new Ov(out var x, "z"); Sink(int(x / 1000000000L));
    using var b := new Ov(out var y, i); if y then Sink(1); end;
    using var c := new Ov(out var z, 1.5); Sink(z.Length);
  end Work;
  public static method Main(): int
    using var g := new Ov(out var b, "z");
    Console.WriteLine(b);
    for var i in 1 ..< 201 do Work(i); end;
    Console.WriteLine(_sum);
    return 0;
  end Main;
)BZL",
                  "10000000000\n3000\n");
}

// §30, §29.3: the recipient lives across a suspension with its own width.
BEZEL_TEST(codegen_out_var_constructor_type_11021, long_lives_across_a_suspension) {
    expectChecked(R"BZL(
  static async method Go(): Task
    using var g := new Gw<long>(10000000001L, out var a);
    var f := lambda(): long => a;
    await Task.Delay(0);
    Console.WriteLine($"{a} {f()}");
  end Go;
  static method It(): IEnumerable<long>
    using var g := new Ov(out var a, "z");
    yield return 0L;
    yield return a;
  end It;
  public static method Main(): int
    Go().Wait();
    for var v in It() do Console.WriteLine(v); end;
    return 0;
  end Main;
)BZL",
                  "10000000001 10000000001\n0\n10000000000\n");
}

// §28.9: a condition that is evaluated again gives back the string of the
// evaluation before it, as at a method call (#11050).
BEZEL_TEST(codegen_out_var_constructor_type_11021, repeated_condition_gives_its_string_back) {
    expectChecked(R"BZL(
  static method Work(i: int)
    var k := i * 4;
    while new Tried(k, out var r).Ok do k := k + 1; Sink((r ?? "").Length); end;
  end Work;
  public static method Main(): int
    for var i in 25 ..< 225 do Work(i); end;
    Console.WriteLine(_sum);
    return 0;
  end Main;
)BZL",
                  "3600\n");
}

// §5.1: at `Gw<long>` the recipient is a `long`, which does not convert to
// `int`.
BEZEL_TEST(codegen_out_var_constructor_type_11021, long_recipient_is_no_int) {
    JitResult r = runAot(program(R"BZL(
  public static method Main(): int
    using var g := new Gw<long>(1L, out var b);
    var n: int := b;
    return n;
  end Main;
)BZL"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the initializer for `n` has a type that is not implicitly "
           "convertible to the target type"));
}

// §22.6: nothing chooses between two constructors that differ only in the type
// of the `out` parameter.
BEZEL_TEST(codegen_out_var_constructor_type_11021, only_the_out_type_differs) {
    JitResult r = runAot(R"BZL(
module M;
import System;
public class Two
  public constructor(out x: int) x := 1; end constructor;
  public constructor(out x: string) x := "a"; end constructor;
end Two;
public class Program
  public static method Main(): int
    using var g := new Two(out var b);
    Console.WriteLine(b);
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "ambiguous call to `new Two`"));
}
