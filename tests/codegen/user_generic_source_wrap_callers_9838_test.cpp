// Regression tests for issue #9838 (the `wrapUserClassAsIEnumerable` callers
// other than the stdlib §5 materializer and the `for`-in lowering) -- a user
// generic `Gen<T>: IEnumerable<T>` read at `T = string` and converted to an
// `IEnumerable<string>` (a local declaration, an argument), or iterated by
// hand through `s.GetEnumerator()`, drove the ERASED (`T -> i32`) template:
// malformed IR (`ret i32` in a function returning `ptr`), a compile failure.
//
// WHAT THE DOCUMENTS REQUIRE: spec §14.1 (v0.361): `Gen<string>` is the
// instantiation whose `T` is `string` throughout (`GetEnumerator`, the
// enumerator's `MoveNext` and `Current`); spec §29.2 / §29.11: the view and
// `e.Current` yield the `string` element.
//
// THE FIX: the three callers (the local-declaration coercion in Setup, the
// call-argument coercion `wrapAsIEnumerableForTarget`, and the direct
// `s.GetEnumerator()` call) now pass the source's instantiation, as the §5
// materializer already did (#9810), so the wrapper drives the instantiated
// `GetEnumerator` / `MoveNext` / `Current`. Every row is RED on the base for
// its own caller (r30-c1 @ de3cd8db0 plus the `for`-in fix of #9935):
// "IR verification failed (malformed IR emitted)".

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

void expectClean(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

const char* const kDecls = R"BZL(
module M;
public class GEn<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: T => _v;
end GEn;
public class Gen<T>: IEnumerable<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new GEn<T>(_v);
  end GetEnumerator;
end Gen;
)BZL";

}  // namespace

// Direct `s.GetEnumerator()` driven by hand (the Calls2 caller), 200x.
BEZEL_TEST(user_generic_source_wrap_callers_9838, manual_get_enumerator_string_200x) {
    expectClean(std::string(kDecls) + R"BZL(
public class Program
  public static method Main(): int
    var k := 0;
    for var i in 0..<200 do
      using var s := new Gen<string>("ab");
      using var e := s.GetEnumerator();
      while e.MoveNext() do
        k := k + e.Current.Length;
        if i = 0 then Console.WriteLine(e.Current); end;
      end;
    end for;
    Console.WriteLine(k);
    return 0;
  end Main;
end Program;
)BZL",
        "ab\nab\nab\n1200\n");
}

// A local declared as `IEnumerable<string>` from the class (the Setup
// local-declaration caller), 200x.
BEZEL_TEST(user_generic_source_wrap_callers_9838, interface_local_from_class_string_200x) {
    expectClean(std::string(kDecls) + R"BZL(
public class Program
  public static method Main(): int
    var k := 0;
    for var i in 0..<200 do
      using var s := new Gen<string>("ab");
      var v: IEnumerable<string> := s;
      for var x in v do
        k := k + x.Length;
        if i = 0 then Console.WriteLine(x); end;
      end;
    end for;
    Console.WriteLine(k);
    return 0;
  end Main;
end Program;
)BZL",
        "ab\nab\nab\n1200\n");
}

// The class passed where an `IEnumerable<string>` parameter is expected (the
// `wrapAsIEnumerableForTarget` caller), 200x.
BEZEL_TEST(user_generic_source_wrap_callers_9838, class_argument_to_iterable_parameter_string_200x) {
    expectClean(std::string(kDecls) + R"BZL(
public class Program
  public static method Total(v: IEnumerable<string>): int
    var k := 0;
    for var x in v do k := k + x.Length; end;
    return k;
  end Total;
  public static method Main(): int
    var k := 0;
    for var i in 0..<200 do
      using var s := new Gen<string>("ab");
      k := k + Total(s);
    end for;
    Console.WriteLine(k);
    return 0;
  end Main;
end Program;
)BZL",
        "1200\n");
}
