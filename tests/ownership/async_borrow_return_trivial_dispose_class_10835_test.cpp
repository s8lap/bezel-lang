// #10835 (§30.5 *No fourth kind*, §28.9, §28.3, v0.363): an `async` body whose
// return type is `Task<T>` for a TRIVIAL-DISPOSE class T, returning a borrow
// (a plain parameter, a capture, a field read) on a non-`await` path.
//
// THE RULE. §30.5 v0.363: "No fourth kind: a non-`await` borrow return is
// rejected. A `return` in an `async` body — an `async` method's or an
// `async` lambda's — whose return type is `Task<T>` for class or interface T,
// whose operand is a borrow and not a `return await`: a bare read of a field
// of `this` or of any object, a plain parameter, a local in the borrowed
// state, a capture, … — is a compile error at the return site, for a
// trivial-dispose class as for any other". The ownership pass's
// `isAsyncPatternAClassResultType` gated on `isNonTrivialDisposeClass`, so at
// a trivial-dispose class (no destructor, no `owned` field — §28.9; a class
// holding only a `string` field is one) the program was ACCEPTED, and the
// task's teardown (§30.5 kind 1, codegen's Pattern A result disposer) freed an
// object its caller still owned: a heap-use-after-free on r30-c1.
//
// THE ORACLE. `runAot`: the program must be rejected at the return site with
// the §30.5 *No fourth kind* diagnostic (on r30-c1 each compiles and its run
// is an ASan heap-use-after-free).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

constexpr const char* kNoFourthKind =
    "may only `return` an OWNED expression on a non-`await` return path";

}  // namespace

// Row 1 — the issue's NON-GENERIC method repro: `GB(x: Box): Task<Box>` awaits
// and returns its plain parameter; `Box` holds only a `string` field.
static const char* k_method_returns_plain_param = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static async method GB(x: Box): Task<Box>
    await Task.Delay(0);
    return x;
  end GB;
  static method Step(i: int): int
    var b := new Box(Mk(i));
    var t := GB(b);
    return Use(t.Result.V) + Use(b.V);
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
public class Box
  public V: string;
  public constructor(v: string)  V := v;  end constructor;
end Box;
)BZL";

BEZEL_TEST(async_borrow_return_trivial_dispose_class_10835,
           reject_async_method_returning_plain_param_at_trivial_dispose_class_spec_30_5_v0_363) {
    auto r = runAot(k_method_returns_plain_param);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoFourthKind));
}


// Row 2 — the issue's NON-GENERIC lambda repro: an expression-bodied async
// lambda typed `Task<Box>` returning the enclosing method's parameter (a
// capture).
static const char* k_lambda_returns_capture = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static method Run(x: Box): Task<Box>
    var f := async lambda(): Task<Box> => x;
    return f();
  end Run;
  static method Step(i: int): int
    var b := new Box(Mk(i));
    var t := Run(b);
    return Use(t.Result.V) + Use(b.V);
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
public class Box
  public V: string;
  public constructor(v: string)  V := v;  end constructor;
end Box;
)BZL";

BEZEL_TEST(async_borrow_return_trivial_dispose_class_10835,
           reject_async_lambda_returning_capture_at_trivial_dispose_class_spec_30_5_v0_363) {
    auto r = runAot(k_lambda_returns_capture);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoFourthKind));
}


// Row 3 — an implicit-`this` field read: `Holder.Get(): Task<Box>` returns its
// `owned` field `B` without `move` (a borrow, §28.3 *Producers*). The owned
// field does not flip `Box`'s own classification (§28.9).
static const char* k_method_returns_field = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static method Mk(i: int): string => i.ToString() + "x";
  static method Use(x: string): int => x.Length;
  static method Step(i: int): int
    var h := new Holder(new Box(Mk(i)));
    using var t := h.Get();
    return Use(t.Result.V) + Use(h.B.V);
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
public class Box
  public V: string;
  public constructor(v: string)  V := v;  end constructor;
end Box;
public class Holder
  public owned B: Box;
  public constructor(owned b: Box)  B := b;  end constructor;
  public async method Get(): Task<Box>
    await Task.Delay(0);
    return B;
  end Get;
end Holder;
)BZL";

BEZEL_TEST(async_borrow_return_trivial_dispose_class_10835,
           reject_async_method_returning_field_read_at_trivial_dispose_class_spec_30_5_v0_363) {
    auto r = runAot(k_method_returns_field);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoFourthKind));
}


// Row 4 — a FIELD-LESS class (`Conn`, one method, nothing to release): the
// rule reads the operand's ownership state, not the class's disposal ceremony.
static const char* k_method_returns_param_fieldless = R"BZL(
module P;
import System;
import System.Threading.Tasks;
public class Program
  static async method Echo(c: Conn): Task<Conn>
    await Task.Delay(0);
    return c;
  end Echo;
  static method Step(i: int): int
    var c := new Conn();
    var t := Echo(c);
    return t.Result.Use() + c.Use();
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
public class Conn
  public method Use(): int => 1;
end Conn;
)BZL";

BEZEL_TEST(async_borrow_return_trivial_dispose_class_10835,
           reject_async_method_returning_plain_param_at_fieldless_class_spec_30_5_v0_363) {
    auto r = runAot(k_method_returns_param_fieldless);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoFourthKind));
}
