// fix #11198 (§30.6 / §14.1, v0.376): an async lambda given to a parameter
// `(T) -> Task<T>` of a generic class's constructor took the parameter's
// declared type as its target. That `T` is the class's, which the creating
// scope does not bind, so the lambda's result had an `int`'s 4-byte slot.
//
// §14.1: at `new R<Num>(...)` the parameter has the type `(Num) -> Task<Num>`.
//
// The rows call through a local copy of the field, so that they show this
// defect and not #11102. Every row is red on the base: stack-buffer-overflow.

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

// The issue's repro, and other results that are wider than an `int`.
BEZEL_TEST(async_lambda_generic_callee_param_11198,
           constructor_parameter_spec_30_6_issue_repro) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
import System.Threading.Tasks;
public record Num(A: long, B: int);
public class R<T>
  public scoped F: (T) -> Task<T>;
  public constructor(scoped f: (T) -> Task<T>) F := f; end constructor;
end R;
public class Program
  public static async method Main(): Task<int>
    using var d := new R<Num>(async lambda(x: Num): Task<Num> => x);
    var fd := d.F;
    var a := await fd(new Num(5000000000L, 3));
    using var e := new R<decimal>(async lambda(x: decimal): Task<decimal> => x);
    var fe := e.F;
    var b := await fe(12.25m);
    using var g := new R<int?>(async lambda(x: int?): Task<int?> => x);
    var fg := g.F;
    var c := await fg(5);
    using var h := new R<string>(async lambda(x: string): Task<string> => x);
    var fh := h.F;
    var s := await fh("abc");
    Console.WriteLine($"{a.A} {a.B} {b} {c ?? -1} {s}");
    return 0;
  end Main;
end Program;
)BZL"),
                  "5000000000 3 12.25 5 abc\n");
}

// The lambda without a return type, without a parameter type, and with a block
// body that suspends.
BEZEL_TEST(async_lambda_generic_callee_param_11198,
           inferred_and_block_lambdas_spec_27_3) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
import System.Threading.Tasks;
public class R<T>
  public scoped F: (T) -> Task<T>;
  public constructor(scoped f: (T) -> Task<T>) F := f; end constructor;
end R;
public class Program
  public static async method Main(): Task<int>
    using var d := new R<long>(async lambda(x: long) => x);
    var fd := d.F;
    var a := await fd(5000000001L);
    using var e := new R<long>(async lambda(x) => x);
    var fe := e.F;
    var b := await fe(5000000002L);
    using var g := new R<long>(async lambda(x: long): Task<long> => do
      await Task.Delay(0);
      return x;
    end);
    var fg := g.F;
    var c := await fg(5000000003L);
    Console.WriteLine($"{a} {b} {c}");
    return 0;
  end Main;
end Program;
)BZL"),
                  "5000000001 5000000002 5000000003\n");
}

// In a body whose own `T` is `bool`, the constructed class's `T` is `long`:
// the target is read with the class's arguments, not with the body's.
BEZEL_TEST(async_lambda_generic_callee_param_11198,
           same_named_parameter_of_the_creating_scope_spec_14_1) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
import System.Threading.Tasks;
public class R<U, T>
  public scoped F: (U) -> Task<T>;
  public constructor(scoped f: (U) -> Task<T>) F := f; end constructor;
end R;
public class Q<T>
  public static async method Go(v: T): Task<long>
    using var d := new R<T, long>(async lambda(x: T): Task<long> => 6000000000L);
    var f := d.F;
    return await f(v);
  end Go;
end Q;
public class Program
  public static async method Main(): Task<int>
    var a := await Q<bool>.Go(true);
    Console.WriteLine(a);
    return 0;
  end Main;
end Program;
)BZL"),
                  "6000000000\n");
}

// An `OwningTask<T>` result and an imported generic class.
BEZEL_TEST(async_lambda_generic_callee_param_11198,
           owning_task_and_imported_class_spec_30_5) {
    const std::vector<ModuleSource> mods = {
        {"Lib", R"BZL(module Lib;
import System;
import System.Threading.Tasks;
public class R<T>
  public scoped F: (T) -> Task<T>;
  public constructor(scoped f: (T) -> Task<T>) F := f; end constructor;
end R;
)BZL"},
        {"M", R"BZL(module M;
import System;
import System.Threading.Tasks;
import Lib;
public class W
  public property V: int;
  public constructor(v: int) V := v; end constructor;
end W;
public class O<T> where T: class
  public scoped F: () -> OwningTask<T>;
  public constructor(scoped f: () -> OwningTask<T>) F := f; end constructor;
end O;
public class Program
  public static async method Main(): Task<int>
    using var o := new O<W>(async lambda(): OwningTask<W> => new W(5));
    var fo := o.F;
    using var w := await fo();
    using var d := new R<long>(async lambda(x: long): Task<long> => x);
    var fd := d.F;
    var a := await fd(5000000000L);
    Console.WriteLine($"{w.V} {a}");
    return 0;
  end Main;
end Program;
)BZL"}};
    printsCleanly(runAotModulesChecked(mods, "M"), "5 5000000000\n");
}
