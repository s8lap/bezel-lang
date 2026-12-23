// fix #11005 (§28.1 clause 3 / §28.3 *Bare-type-parameter returns* / §28.9,
// v0.369): a generic method that declares its result `owned T` returned a freed
// string at `T = string`.
//
// §28.1 clause 3: at a runtime-managed type the `owned` marker is erased by the
// substitution, and the substituted signature is the unmarked one. So
// `Id<T>(owned x: T): owned T` at `string` hands over a copy, exactly as
// `Id<T>(x: T): T` does (#10459, #5301). The callee did not take that copy: the
// caller released its argument after the call and then read the result.
//
// Every row is red on the base; its comment gives the base's result. Each
// program calls `Work` 200 times and prints the sum of the lengths read (690 for
// "a0" to "a199").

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

// The issue's repro, with an arrow body and with a block body, bound to a new
// local and assigned to an existing one. Base: heap-use-after-free.
BEZEL_TEST(generic_owned_type_param_return_string_11005,
           arrow_and_block_body_spec_28_1_clause_3_issue_repro) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
public class G
  public static method Id<T>(owned x: T): owned T => move x;
  public static method Block<T>(owned x: T): owned T
    return x;
  end Block;
end G;
public class Program
  static method Work(k: int): int
    var a := G.Id<string>("a" + k.ToString());
    var b: string? := null;
    b := G.Block<string>("a" + k.ToString());
    return a.Length + b!.Length;
  end Work;
  public static method Main(): int
    var tot := 0;
    for var k in 0..<200 do tot := tot + Program.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL"),
                  "1380\n");
}

// The result of one such call is the result of another. The local `y` and the
// arrow body each forward the copy the inner call made. Base:
// heap-use-after-free.
BEZEL_TEST(generic_owned_type_param_return_string_11005,
           forwarded_result_spec_28_1_clause_3) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
public class G
  static method In<T>(owned x: T): owned T => move x;
  public static method Arrow<T>(owned x: T): owned T => G.In<T>(move x);
  public static method Local<T>(owned x: T): owned T
    var y := G.In<T>(move x);
    return y;
  end Local;
end G;
public class Program
  static method Work(k: int): int
    var a := G.Arrow<string>("a" + k.ToString());
    var b := G.Local<string>("a" + k.ToString());
    return a.Length + b.Length;
  end Work;
  public static method Main(): int
    var tot := 0;
    for var k in 0..<200 do tot := tot + Program.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL"),
                  "1380\n");
}

// The class's own type parameter, called through a base class and through an
// interface. Base: heap-use-after-free.
BEZEL_TEST(generic_owned_type_param_return_string_11005,
           virtual_and_interface_dispatch_spec_28_3_clause_2) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
public interface IId<T>
  method Id(owned x: T): owned T;
end IId;
public class B<T>: IId<T>
  public virtual method Id(owned x: T): owned T => move x;
end B;
public class D<T>: B<T>
  public override method Id(owned x: T): owned T
    return x;
  end Id;
end D;
public class Program
  static method Work(k: int): int
    var d := new D<string>();
    var b: B<string> := d;
    var i: IId<string> := d;
    var x := b.Id("a" + k.ToString());
    var y := i.Id("a" + k.ToString());
    return x.Length + y.Length;
  end Work;
  public static method Main(): int
    var tot := 0;
    for var k in 0..<200 do tot := tot + Program.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL"),
                  "1380\n");
}

// A body that returns the fresh string of a function value. Base: the caller
// never released it (LeakSanitizer: 7290 bytes in 400 allocations).
BEZEL_TEST(generic_owned_type_param_return_string_11005,
           function_value_result_is_released_spec_28_9) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
public class G
  public static method Run<T>(f: () -> owned T): owned T => f();
end G;
public class Program
  static method Work(k: int): int
    var a := G.Run<string>(lambda() => "a" + k.ToString());
    return a.Length;
  end Work;
  public static method Main(): int
    var tot := 0;
    for var k in 0..<200 do tot := tot + Program.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL"),
                  "690\n");
}

// The generic class is declared in another module. Base: heap-use-after-free.
BEZEL_TEST(generic_owned_type_param_return_string_11005,
           imported_generic_class_spec_28_1_clause_3) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", R"BZL(module Lib;
import System;
public class C<T>
  public method Id(owned x: T): owned T => move x;
end C;
)BZL"});
    mods.push_back({"App", R"BZL(module App;
import System;
import Lib;
public class Program
  static method Work(k: int): int
    var c := new C<string>();
    var a := c.Id("a" + k.ToString());
    return a.Length;
  end Work;
  public static method Main(): int
    var tot := 0;
    for var k in 0..<200 do tot := tot + Program.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL"});
    printsCleanly(runAotModulesChecked(mods, "App"), "690\n");
}
