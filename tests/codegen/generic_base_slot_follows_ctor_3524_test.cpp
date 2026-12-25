// narrow #3524 (§14.1 Generic declarations, §22.12 Static members, §12.1
// Virtual dispatch, v0.377): a method slot that a class without type
// parameters inherits from a generic base reads the static cells that the
// constructor of the base wrote.
//
// Per §14.1 an instantiation has members of its own, and per §22.12 a static
// field of a generic class has one cell per instantiation. On staging
// 70795a509 the implicit base call of `class D: G<string>` runs the one
// constructor compiled for the erased template when `G<string>` is laid out
// like the template, and that constructor writes the TEMPLATE's cells. #10009
// gave every inherited method slot of `D` the instantiation's body, which
// reads the INSTANTIATION's cells: a method reference, `Set<D>.Contains` and
// `Array<D>.Contains` read 0 where the constructor had counted 2.
//
// The base call runs the constructor of the instantiation now (fix #3524,
// generic_base_ctor_call_3524_test.cpp), so both use the instantiation's cell.
// Each row prints what goes through the SLOT.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

namespace {

void expectOutput(const std::string& src, const std::string& out) {
    auto r = bezel::test::runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

const std::string kHead = R"bzl(module M;
import System;
import System.Collections.Generic;
)bzl";

// `G<T>` has no field of type `T`: every instantiation is laid out like
// the template, so the implicit base call runs the template's constructor.
const std::string kCounted = R"bzl(public class G<T>
  public static c: int := 0;
  public constructor() c := c + 1; end constructor;
  public virtual method V(): int => c;
end G;
)bzl";

std::string program(const std::string& classes, const std::string& body) {
    return kHead + classes +
           "public class Program\n  public static method Main(): int\n" + body +
           "    return 0;\n  end Main;\nend Program;\n";
}

}  // namespace

// Base 70795a509: prints 0. The reference is a thunk over the slot.
BEZEL_TEST(codegen_generic_base_slot_follows_ctor_3524,
           method_reference_reads_what_the_constructor_wrote) {
    expectOutput(program(kCounted + R"bzl(public class D: G<string> public z: int := 1; end D;
)bzl",
                         R"bzl(    using var p := new D(); using var q := new D();
    var f: () -> int := q.V;
    Console.WriteLine(f());
)bzl"),
                 "2\n");
}

// Base 70795a509: prints "False False". §8.3: the lookups call the user's
// Equals and GetHashCode, which are slots of D.
BEZEL_TEST(codegen_generic_base_slot_follows_ctor_3524,
           set_and_array_find_by_user_equality) {
    expectOutput(program(R"bzl(public class G<T>
  public static c: int := 0;
  public constructor() c := c + 1; end constructor;
  public override method Equals(o: Object?): bool => c = 2;
  public override method GetHashCode(): int => c;
end G;
public class D: G<long> public z: int := 1; end D;
)bzl",
                         R"bzl(    using var p := new D(); using var q := new D();
    var s := new Set<D>(); s.Add(p);
    var a := new Array<D>(); a.Add(p);
    Console.WriteLine($"{s.Contains(q)} {a.Contains(q)}");
)bzl"),
                 "True True\n");
}

// Base 70795a509: prints 0. `G<T>` does not implement IEnumerable<T>, so
// its `GetEnumerator` is an ordinary method (§29.1).
BEZEL_TEST(codegen_generic_base_slot_follows_ctor_3524,
           a_method_that_only_has_the_name_getenumerator) {
    expectOutput(program(R"bzl(public class G<T>
  public static c: int := 0;
  public constructor() c := c + 1; end constructor;
  public virtual method GetEnumerator(): int => c;
end G;
public class D: G<string> public z: int := 1; end D;
)bzl",
                         R"bzl(    using var p := new D(); using var q := new D();
    var f: () -> int := q.GetEnumerator;
    Console.WriteLine(f());
)bzl"),
                 "2\n");
}

// Base 70795a509: prints 0. The implicit call fills the default (§22.5) and
// runs the template's constructor at every type argument.
BEZEL_TEST(codegen_generic_base_slot_follows_ctor_3524,
           constructor_with_a_default_parameter) {
    expectOutput(program(R"bzl(public class G<T>
  public static c: int := 0;
  public constructor(n: int := 1) c := c + n; end constructor;
  public virtual method V(): int => c;
end G;
public class D: G<string> public z: int := 1; end D;
)bzl",
                         R"bzl(    using var p := new D(); using var q := new D();
    var f: () -> int := q.V;
    Console.WriteLine(f());
)bzl"),
                 "2\n");
}

// Base 70795a509: prints 0. `E` has the slot from `G<int>` through `D`,
// whose constructor makes the implicit call.
BEZEL_TEST(codegen_generic_base_slot_follows_ctor_3524, class_two_levels_below) {
    expectOutput(program(kCounted + R"bzl(public class D: G<int>
  public z: int := 1;
  public constructor() z := 5; end constructor;
end D;
public class E: D public y: int := 2; end E;
)bzl",
                         R"bzl(    using var p := new E(); using var q := new E();
    var f: () -> int := q.V;
    Console.WriteLine($"{f()} {q.z}");
)bzl"),
                 "2 5\n");
}

// CONTROL, green on the base. `base("s")` is lowered at the instantiation
// and `G<string>` lays `_i` out behind a pointer, so the slot must hold the
// instantiation's body. Red under the wrong fix "every inherited slot keeps
// the template's body" (0b3fb2aa3): AddressSanitizer SEGV in `Put`.
BEZEL_TEST(codegen_generic_base_slot_follows_ctor_3524,
           control_explicit_base_call_keeps_the_instantiation) {
    expectOutput(program(R"bzl(public class G<T>
  protected _v: T;
  protected _i: int := 5;
  public constructor(v: T) _v := v; end constructor;
  public virtual method Put(k: int) _i := k; end Put;
  public method Tag(): T => _v;
  public method Get(): int => _i;
end G;
public class D: G<string>
  public constructor() base("s"); end constructor;
end D;
)bzl",
                         R"bzl(    var r := "";
    for var turn in 0..<200 do
      using var q := new D();
      var p: (int) -> () := q.Put;
      var before := q.Tag();
      p(-1);
      r := $"{before} {q.Get()} {q.Tag()}";
    end for;
    Console.WriteLine(r);
)bzl"),
                 "s -1 s\n");
}

// Base 70795a509: prints "0 0 False". The slots come from `G<T>`, two generic
// levels up; the constructors of `M<T>` and `G<T>` that run are the template's.
BEZEL_TEST(codegen_generic_base_slot_follows_ctor_3524,
           two_generic_levels_between) {
    expectOutput(program(R"bzl(public class G<T>
  public static c: int := 0;
  public constructor(n: int) c := c + n; end constructor;
  public virtual method V(): int => c;
  public override method Equals(o: Object?): bool => c = 2;
  public override method GetHashCode(): int => 7;
end G;
public class M<T>: G<T>
  public static m: int := 0;
  public constructor() base(1); m := m + 10; end constructor;
  public virtual method W(): int => m;
end M;
public class D: M<string> public z: int := 1; end D;
)bzl",
                         R"bzl(    using var p := new D(); using var q := new D();
    var f: () -> int := q.V; var g: () -> int := q.W;
    var s := new Set<D>(); s.Add(p);
    Console.WriteLine($"{f()} {g()} {s.Contains(q)}");
)bzl"),
                 "2 20 True\n");
}
