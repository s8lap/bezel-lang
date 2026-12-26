// fix #11485 (§27.1 / §14.1, v0.377): a function type over a type PARAMETER
// — as a method's parameter, or as a record's component — was lowered with
// the ERASED shape of the parameter where the call site's shape was known,
// so the call's result was an `i32` where the callee returns a pointer, and
// the module failed IR verification.
//
// §27.1: a function type is written `(params) -> returnType`, and the type
// parameter may stand in for a parameter's type there as it does anywhere
// else (§14.1). §14.1: at `Use<int>` the parameter's type is
// `(ref int) -> int` — the shape the CONCRETE twin compiles.
//
// The rows are the issue's repro (a function-typed parameter) and the
// record-component variant from the issue's comments. The control is the
// same program with the function type written concretely, which compiles and
// runs on the unfixed compiler.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The program compiled, ran, printed `out` and exited with 0, and neither
// AddressSanitizer nor LeakSanitizer reported anything.
void printsCleanly(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The issue's repro: the parameter's type is `(ref T) -> T`, and the call
// instantiates the method at `int`.
BEZEL_TEST(generic_fn_type_over_type_param_11485,
           spec_27_1_function_typed_parameter_over_type_param) {
    printsCleanly(runAotChecked(R"BZL(module P;
public class Program
  static method Use<T>(f: (ref T) -> T, v: T): T
    var j: T := v;
    return f(ref j);
  end Use;
  public static method Main(): int
    Console.WriteLine(Use<int>(lambda(ref x: int) => x + 1, 7));
    return 0;
  end Main;
end Program;
)BZL"),
                "8\n");
}

// The record-component variant from the issue's comments: the component's
// type is `() -> T` and the closure captures the type parameter's value.
//
// The oracle is the plain AOT path: the program leaks the record's box (the
// issue records the same leak on the unfixed compiler), so the sanitizer
// tier would report a pre-existing leak rather than this defect.
BEZEL_TEST(generic_fn_type_over_type_param_11485,
           spec_14_1_record_component_over_type_param) {
    JitResult r = runAot(R"BZL(module M;
import System;
public record RF<T>(Fn: () -> T);
public class Program
  static method F<T>(v: T): RF<T>
    return new RF<T>(lambda(): T => v);
  end F;
  static method Make(i: int): RF<string>
    var v: string := $"abcdefghijklmnopqrstuvwxyz{i}";
    return F(v);
  end Make;
  static method Churn(i: int): int
    var a: string := $"ZZZZZZZZZZZZZZZZZZZZZZZZZZ{i}";
    var b: string := $"YYYYYYYYYYYYYYYYYYYYYYYYYY{i}";
    return a.Length + b.Length;
  end Churn;
  public static method Main(): int
    var ok := 0;
    var n := 0;
    for var i in 0..<200 do
      var r := Program.Make(i);
      n := n + Program.Churn(i);
      var s: string := r.Fn();
      n := n + Program.Churn(i);
      if s = $"abcdefghijklmnopqrstuvwxyz{i}" then ok := ok + 1; end if;
    end for;
    Console.WriteLine($"ok={ok} n={n}");
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "ok=200 n=22760\n");
}

// The control: the same method with the function type written CONCRETELY.
// It compiles and runs on the unfixed compiler, so the defect needs the type
// parameter in the function type.
BEZEL_TEST(generic_fn_type_over_type_param_11485,
           spec_27_1_concrete_function_type_twin_admits) {
    printsCleanly(runAotChecked(R"BZL(module P;
public class Program
  static method Use(f: (ref int) -> int, v: int): int
    var j: int := v;
    return f(ref j);
  end Use;
  public static method Main(): int
    Console.WriteLine(Use(lambda(ref x: int) => x + 1, 7));
    return 0;
  end Main;
end Program;
)BZL"),
                "8\n");
}
