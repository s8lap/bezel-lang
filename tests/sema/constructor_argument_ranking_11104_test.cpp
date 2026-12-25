// fix #11104 and #6690 (§22.6, §5.1, §22.7, §12.8, §22.10, v0.377): the
// constructor that a call runs is chosen as a method overload is.
//
// §22.6 ranks the applicable candidates only, and §5.1 decides which ones are:
// an `Array<int>` converts to neither `string` nor `Array<string>` nor
// `Array<Object>` (§12.9). For constructors, sema gave up on an argument of a
// built-in generic type, and codegen took the first declared constructor whose
// types looked alike: the `string` constructor got the address of an array.
//
// The positions are `new`, `this(...)`, `base(...)` and the inheritance clause.
// The rows with a refusal are the other side: where no constructor applies, and
// where the ownership check has to look at the constructor that is called.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

// The repro of #11104. It ended with SIGSEGV.
BEZEL_TEST(constructor_argument_ranking_11104, string_and_array_of_int_spec_22_6) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class B
  public S: string;
  public constructor(v: string) S := v; end constructor;
  public constructor(v: Array<int>) S := "Array"; end constructor;
end B;
public class Program
  public static method Main(): int
    var xs: Array<int> := [1];
    using var b := new B(xs);
    Console.WriteLine(b.S);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("Array\n"));
}

// The repro of #6690: the two differ in the type argument only.
BEZEL_TEST(constructor_argument_ranking_11104, array_of_string_and_array_of_int_spec_12_9) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class K
  public Tag: string;
  public constructor(v: Array<string>) Tag := "first"; end constructor;
  public constructor(v: Array<int>) Tag := "second"; end constructor;
end K;
public class Program
  public static method Main(): int
    using var g := new Array<int>();
    using var k := new K(g);
    Console.WriteLine(k.Tag);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("second\n"));
}

BEZEL_TEST(constructor_argument_ranking_11104, array_of_object_fits_neither_spec_5_1) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class K
  public Tag: string;
  public constructor(v: Array<string>) Tag := "first"; end constructor;
  public constructor(v: Array<int>) Tag := "second"; end constructor;
end K;
public class Program
  public static method Main(): int
    using var g := new Array<Object>();
    using var k := new K(g);
    Console.WriteLine(k.Tag);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, false);
    BEZEL_EXPECT_EQ(diagnosticMessageContains(r, "no overload of `new K` is applicable"), true);
}

BEZEL_TEST(constructor_argument_ranking_11104, type_parameter_and_array_of_it_spec_14_1) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class B<T>
  public Tag: string;
  public constructor(v: T) Tag := "first"; end constructor;
  public constructor(v: Array<T>) Tag := "second"; end constructor;
end B;
public class Program
  public static method Main(): int
    var xs: Array<string> := ["a"];
    using var b := new B<string>(xs);
    Console.WriteLine(b.Tag);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("second\n"));
}

BEZEL_TEST(constructor_argument_ranking_11104, this_base_and_inheritance_clause_spec_12_8) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class K
  public Tag: string := "";
  public constructor(v: string) Tag := Tag + "first"; end constructor;
  public constructor(v: Array<int>) Tag := Tag + "second"; end constructor;
  public constructor(n: int, v: Array<int>) this(v); end constructor;
end K;
public class D: K
  public constructor(v: Array<int>) base(v); end constructor;
end D;
public class E(v: Array<int>): K(v)
end E;
public class Program
  public static method Main(): int
    var xs: Array<int> := [1];
    using var a := new K(1, xs);
    using var b := new D(xs);
    using var c := new E(xs);
    Console.WriteLine($"{a.Tag} {b.Tag} {c.Tag}");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("second second second\n"));
}

BEZEL_TEST(constructor_argument_ranking_11104, base_call_without_an_applicable_constructor_spec_22_6) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class K
  public Tag: string;
  public constructor(v: string) Tag := "first"; end constructor;
  public constructor(v: Array<string>) Tag := "second"; end constructor;
end K;
public class D: K
  public constructor(v: Array<int>) base(v); end constructor;
end D;
public class Program
  public static method Main(): int
    var xs: Array<int> := [1];
    using var k := new D(xs);
    Console.WriteLine(k.Tag);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, false);
    BEZEL_EXPECT_EQ(diagnosticMessageContains(r, "no overload of `base(...)` constructor chain call in `D` is applicable"), true);
}

// §28.8: the parameter `r` is a borrow, and the constructor that is called takes
// ownership. The check looked at the first constructor, and `Res` was freed twice.
BEZEL_TEST(constructor_argument_ranking_11104, borrow_into_the_owned_parameter_of_the_called_constructor_spec_28_8) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class Res
  public V: int := 7;
end Res;
public class K
  public N: int;
  public constructor(v: string) N := 1; end constructor;
  public constructor(owned v: Res) N := v.V; end constructor;
end K;
public class D: K
  public constructor(r: Res) base(r); end constructor;
end D;
public class Program
  public static method Main(): int
    using var r := new Res();
    using var d := new D(r);
    Console.WriteLine(d.N);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, false);
    BEZEL_EXPECT_EQ(diagnosticMessageContains(r, "a borrow cannot be passed where an `owned` value is required"), true);
}

BEZEL_TEST(constructor_argument_ranking_11104, move_into_the_owned_parameter_spec_22_3) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class Res
  public V: int := 7;
end Res;
public class K
  public N: int;
  public constructor(v: string) N := 1; end constructor;
  public constructor(owned v: Res) N := v.V; end constructor;
end K;
public class Program
  public static method Main(): int
    var r := new Res();
    using var k := new K(move r);
    Console.WriteLine(k.N);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n"));
}

BEZEL_TEST(constructor_argument_ranking_11104, pure_constructor_calls_the_pure_overload_spec_22_15) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class K
  public Tag: string;
  public constructor(v: string) Tag := "first"; end constructor;
  public pure constructor(v: Array<int>) Tag := "second"; end constructor;
end K;
public class D: K
  public pure constructor(v: Array<int>) base(v); end constructor;
end D;
public class Program
  public static method Main(): int
    var xs: Array<int> := [1];
    using var k := new D(xs);
    Console.WriteLine(k.Tag);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("second\n"));
}

// A constructor that binds the call only through its default competes with the
// primary constructor. The call ended in an internal error.
BEZEL_TEST(constructor_argument_ranking_11104, this_call_that_fills_a_default_beside_the_primary_spec_22_5) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class K(a: long, b: string := "x")
  public Tag: string := "primary";
  public constructor(a: int, b: long := 42L) this(1L, "p"); Tag := $"int {a} {b}"; end constructor;
  public constructor(a: double, b: string? := null) this(1L, "p"); Tag := "double"; end constructor;
  public constructor(a: bool, b: bool, c: bool) this(a := 5); end constructor;
end K;
public class Program
  public static method Main(): int
    using var k := new K(true, true, true);
    Console.WriteLine(k.Tag);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("int 5 42\n"));
}

// §5.1: a `T?` converts to no type without `?`, `Object` included.
BEZEL_TEST(constructor_argument_ranking_11104, nullable_argument_does_not_convert_to_object_spec_5_1) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class Animal
end Animal;
public class Dog: Animal
end Dog;
public class K
  public Tag: string;
  public constructor(v: Animal?) Tag := "Animal?"; end constructor;
  public constructor(v: Object) Tag := "Object"; end constructor;
end K;
public class D(a: Dog?): K(a)
end D;
public class Program
  public static method Main(): int
    var none: Dog? := null;
    using var k := new D(none);
    using var n := new K(none);
    Console.WriteLine($"{k.Tag} {n.Tag}");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("Animal? Animal?\n"));
}

// Only the exceptions that the library declares with it are an `IFailure`.
// `TimeoutException` is one, `InvalidOperationException` is not.
BEZEL_TEST(constructor_argument_ranking_11104, exception_that_is_no_failure_spec_5_1) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class K
  public Tag: string;
  public constructor(v: IFailure) Tag := "IFailure"; end constructor;
  public constructor(v: string) Tag := "string"; end constructor;
end K;
public class Program
  public static method Main(): int
    using var x := new InvalidOperationException("z");
    using var k := new K(x);
    Console.WriteLine(k.Tag);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, false);
    BEZEL_EXPECT_EQ(diagnosticMessageContains(r, "no overload of `new K` is applicable"), true);
}

// The primary constructor takes the named argument exactly as well as the other
// one, and fills no default. The other one ran.
BEZEL_TEST(constructor_argument_ranking_11104, named_clause_argument_selects_the_primary_spec_22_10) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class K(c: long)
  public Tag: string := $"primary {c}";
  public constructor(c: long, a: string? := null) this(1L); Tag := "other"; end constructor;
end K;
public class D(i: int): K(c := i)
end D;
public class Program
  public static method Main(): int
    using var k := new D(3);
    Console.WriteLine(k.Tag);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("primary 3\n"));
}

// §22.6 *Lambda-literal arguments*: the parameter of the lambda takes the type
// that each candidate gives it, and the body is typed there.
BEZEL_TEST(constructor_argument_ranking_11104, lambda_is_typed_at_each_constructor_spec_22_6) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class K
  public Tag: string;
  public constructor(f: (int) -> long) Tag := $"long {f(3)}"; end constructor;
  public constructor(f: (int) -> int) Tag := $"int {f(3)}"; end constructor;
  public constructor(f: (string) -> int) Tag := $"string {f("four")}"; end constructor;
  public constructor(m: int) this(lambda(x) => x * m); end constructor;
end K;
public class D: K
  public constructor() base(lambda(x) => x.Length); end constructor;
end D;
public class Program
  public static method Main(): int
    using var k := new K(5);
    using var d := new D();
    Console.WriteLine($"{k.Tag}, {d.Tag}");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("int 15, string 4\n"));
}

// §7.4: the condition of the `if` expression narrows its own branches, so the
// argument is a `string` and an `int`.
BEZEL_TEST(constructor_argument_ranking_11104, conditional_argument_with_a_narrowed_branch_spec_7_4) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Collections.Generic;
public class K
  public Tag: string;
  public constructor(v: string) Tag := $"string {v}"; end constructor;
  public constructor(v: int) Tag := $"int {v}"; end constructor;
end K;
public class S(n: string?): K((if n is not null then n else "z"))
end S;
public class I: K
  public constructor(n: int?) base((if n = null then 7 else n)); end constructor;
end I;
public class J(n: int?): K((if n <> null then n else 9))
end J;
public class Program
  public static method Main(): int
    using var a := new S("q");
    using var b := new S(null);
    using var c := new I(5);
    using var d := new I(null);
    using var e := new J(6);
    using var f := new J(null);
    Console.WriteLine($"{a.Tag}, {b.Tag}, {c.Tag}, {d.Tag}, {e.Tag}, {f.Tag}");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("string q, string z, int 5, int 7, int 6, int 9\n"));
}

// §22.6 and §30.6: a lambda whose own return type is not read off its body (an
// `async` one, one that throws, one that is `null`) and one with a `ref`
// parameter still choose by their parameters.
BEZEL_TEST(constructor_argument_ranking_11104, async_throwing_null_and_ref_lambdas_choose_by_their_parameters_spec_22_6) {
    const auto r = runAot(R"bzl(module M;
import System;
import System.Threading.Tasks;
public class A
  public Tag: string;
  public constructor(f: (string) -> Task<int>) Tag := "string"; end constructor;
  public constructor(f: (int) -> Task<int>) Tag := $"int {f(4).Result}"; end constructor;
end A;
public class B
  public Tag: string;
  public constructor(f: (string) -> int) Tag := "string"; end constructor;
  public constructor(f: (int) -> int) Tag := "int"; end constructor;
end B;
public class N
  public Tag: string;
  public constructor(f: (int) -> int) Tag := "int"; end constructor;
  public constructor(f: (int) -> string?) Tag := "string?"; end constructor;
end N;
public class R
  public Tag: string;
  public constructor(f: (int) -> int) Tag := "value"; end constructor;
  public constructor(f: (ref int) -> int) Tag := "ref"; end constructor;
  public constructor() this(lambda(ref x: int): int => x); end constructor;
end R;
public class Program
  public static method Main(): int
    using var a := new A(async lambda(x: int) => x * 2);
    using var b := new B(lambda(x: int) => throw new InvalidOperationException("no"));
    using var n := new N(lambda(x: int) => null);
    using var q := new R();
    Console.WriteLine($"{a.Tag}, {b.Tag}, {n.Tag}, {q.Tag}");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("int 8, int, string?, ref\n"));
}

// §7.4: "`ref` parameters do not narrow", so the branch stays a `string?`: the
// call in the condition can write the same variable through `w`.
BEZEL_TEST(constructor_argument_ranking_11104, ref_parameter_in_a_branch_does_not_narrow_spec_7_4) {
    const auto r = runAot(R"bzl(module M;
import System;
public class Program
  static method Clear(ref v: string?): bool
    v := null;
    return true;
  end Clear;
  static method G(ref v: string?, ref w: string?, d: string): int
    var x := (if v <> null and Clear(ref w) then v else d);
    return x.Length;
  end G;
  public static method Main(): int
    var m: string? := "a";
    Console.WriteLine(G(ref m, ref m, "b"));
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_EQ(r.ran, false);
    BEZEL_EXPECT_EQ(diagnosticMessageContains(r, "requires narrowing it to non-null first"), true);
}
