// fix #11220 (§27.1 / §23.1 / §27.7, v0.376): a call through a function-typed
// property, `n.Mk()`, got no type from sema, so `var a := n.Mk()` had an
// `int`'s slot and `a` was read as an `int`.
//
// §27.1 names "a parameter, local, field, or property of function type" as
// callable values; the call's type is the function type's return type, for a
// property as for a field (#1138).
//
// Every row is red on the base; its comment gives the base's result. The
// refusals are in tests/sema/function_property_call_result_type_11220_test.cpp.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotChecked;
using bezel::test::runAotModulesChecked;

namespace {

// The sanitizer leg ran, the program printed `out` and exited with 0, and
// neither AddressSanitizer nor LeakSanitizer reported anything.
void printsCleanly(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The issue's repro, and the other result types that are not read as an `int`.
// Base: `[0] [0]`, `[]`, `1`, `1`, `113`, `-294967296`, and `0` for the class.
BEZEL_TEST(function_property_call_result_type_11220,
           inferred_local_spec_27_1_issue_repro) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
public record Rec(S: string, N: int);
public class W
  public property V: int;
  public constructor(v: int) V := v; end constructor;
end W;
public class N
  public property Mk: () -> Rec := lambda(): Rec => new Rec("z", 4);
  public property D: (decimal) -> decimal := lambda(x: decimal): decimal => x;
  public property I: () -> int? := lambda(): int? => 5;
  public property L: () -> long? := lambda(): long? => 5000000000L;
  public property C: () -> char := lambda(): char => 'q';
  public property U: () -> uint := lambda(): uint => 4000000000U;
  public property O: () -> owned W := lambda() => new W(6);
end N;
public class Program
  public static method Main(): int
    using var n := new N();
    var a := n.Mk();
    Console.WriteLine($"[{a.S}] [{a.N}]");
    var d := n.D(12.25m);
    var i := n.I();
    var l := n.L();
    var c := n.C();
    var u := n.U();
    Console.WriteLine($"{d} {i ?? -1} {l ?? -1L} {c} {u}");
    using var o := n.O();
    Console.WriteLine(o.V);
    return 0;
  end Main;
end Program;
)BZL"),
                  "[z] [4]\n12.25 5 5000000000 q 4000000000\n6\n");
}

// The other ways to reach the property: by its bare name and through `this`,
// inherited, static, computed, through an interface, and in a lambda whose
// result type is inferred from the call. Base: "IR verification failed" for the
// lambda; without it `0` and an empty text for each value.
BEZEL_TEST(function_property_call_result_type_11220,
           every_access_form_spec_23_1) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
public record Rec(S: string, N: int);
public interface IHas
  property Mk: () -> Rec;
end IHas;
public class B
  private _d: (decimal) -> decimal := lambda(x: decimal): decimal => x;
  public property D: (decimal) -> decimal => _d;
  public static property St: () -> Rec => lambda(): Rec => new Rec("s", 2);
end B;
public class N: B, IHas
  public property Mk: () -> Rec := lambda(): Rec => new Rec("z", 4);
  public method Own(): int
    var a := Mk();
    var b := this.Mk();
    return a.N + b.N;
  end Own;
end N;
public class Program
  public static method Main(): int
    var n := new N();
    var i: IHas := n;
    var a := i.Mk();
    var d := n.D(12.25m);
    var s := B.St();
    var g := lambda() => n.D(2.5m);
    Console.WriteLine($"{n.Own()} {a.S}{a.N} {d} {s.S}{s.N} {g()}");
    return 0;
  end Main;
end Program;
)BZL"),
                  "8 z4 12.25 s2 2.5\n");
}

// A property of an imported class. Base: `[0] []`.
BEZEL_TEST(function_property_call_result_type_11220,
           imported_class_spec_27_1) {
    const std::vector<ModuleSource> mods = {
        {"Lib", R"BZL(module Lib;
import System;
public record Rec(S: string, N: int);
public class N
  public property Mk: () -> Rec := lambda(): Rec => new Rec("z", 4);
  public property D: (decimal) -> decimal := lambda(x: decimal): decimal => x;
end N;
)BZL"},
        {"M", R"BZL(module M;
import System;
import Lib;
public class Program
  public static method Main(): int
    using var n := new N();
    var a := n.Mk();
    var d := n.D(12.25m);
    Console.WriteLine($"[{a.S}{a.N}] [{d}]");
    return 0;
  end Main;
end Program;
)BZL"}};
    printsCleanly(runAotModulesChecked(mods, "M"), "[z4] [12.25]\n");
}
