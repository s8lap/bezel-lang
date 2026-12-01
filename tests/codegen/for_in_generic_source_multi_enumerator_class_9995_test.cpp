// Regression tests for issue #9995 -- a user GENERIC source whose
// `GetEnumerator` returns ONE OF TWO generic enumerator classes was driven as
// the FIRST class, so the other class's enumerator was read at the wrong
// field offsets.
//
// WHAT THE DOCUMENTS REQUIRE: spec §29.2 (v0.361): a `for` over an
// `IEnumerable<T>` value calls `GetEnumerator()` and drives THE ENUMERATOR IT
// RETURNS -- `MoveNext` and `Current` of that object, not of another class.
// Spec §14.1: a generic class's members run at the instantiation, so
// `Two<int>`'s enumerators are `EnA<int>` / `EnB<int>`. Spec §14.2: an
// instance's identity is its per-instantiation type descriptor, so the two
// enumerator classes are told apart at run time.
//
// THE DEFECT: `possibleEnumeratorClasses` gives no set for a GENERIC source
// (its instances carry a per-instantiation descriptor, #9907), so
// `lowerIEnumerableFor` fell back to #9841's "the first class the return
// expressions name" -- a GUESS -- and drove EVERY enumerator as that class.
// MEASURED on the issue's repro: `1600` where `4000` is expected (the `EnB`
// objects contribute 0, because `EnB`'s `_v` sits at a different offset than
// `EnA`'s), and at `T = string` the base fails IR verification while the
// unchecked spelling dies with an ASan SEGV.
//
// THE FIX: the generic source's `GetEnumerator` return expressions name a SET
// of enumerator classes; each is read at the source's own instantiation
// (`EnA<T>` under `T -> int` is `EnA<int>`), and the loop tests the
// enumerator's per-instantiation descriptor at run time, driving the arm the
// object IS (`genericSourceEnumeratorArms`, `emitEnumeratorClassSwitch`).
//
// Both rows are RED on the base (r30-c1 @ c7d0cfaf6): the int row prints
// `1600`, and the string row does not compile (IR verification failure).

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

}  // namespace

// #9995's literal repro (`p11i_int_only.bzl`): `Two<int>`'s `GetEnumerator`
// returns `EnA<int>` for `k = 0` and `EnB<int>` for `k = 1`. The loop must
// drive each enumerator as the class it IS: 200 x (2*4 + 3*4) = 4000.
// Base: `1600` -- the `EnB` objects are driven as `EnA`, whose field offsets
// read `EnB`'s `_pad` as `_i` and the high half of `_pad` as `_v`.
BEZEL_TEST(for_in_generic_source_multi_enumerator_class_9995,
           two_int_enumerator_classes_200x) {
    expectClean(R"BZL(
module P;
public class EnA<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _v;
end EnA;
public class EnB<T>: IEnumerator<T>
  private _pad: long := 0L;
  private _v: T;
  private _j: int := 0;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _j := _j + 1;
    return _j <= 3;
  end MoveNext;
  public property Current: T => _v;
end EnB;
public class Two<T>: IEnumerable<T>
  private _v: T;
  private _k: int;
  public constructor(v: T, k: int) _v := v; _k := k; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    if _k = 0 then return new EnA<T>(_v); end if;
    return new EnB<T>(_v);
  end GetEnumerator;
end Two;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      for var k in 0..<2 do
        using var n := new Two<int>(4, k);
        for var x in n do acc := acc + x; end;
      end for;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL",
        "4000\n");
}

// The same shape at `T = string` (the issue's second measurement): the
// element is a `string`, so the loop variable is a `ptr` and the enumerator's
// `Current` is read at the instantiation. 200 x (2*3 + 3*3) = 3000.
// Base: the program does not compile (IR verification failure -- the erased
// `T -> i32` `Current` in a `ptr`-typed function).
BEZEL_TEST(for_in_generic_source_multi_enumerator_class_9995,
           two_string_enumerator_classes_200x) {
    expectClean(R"BZL(
module P;
public class EnA<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _v;
end EnA;
public class EnB<T>: IEnumerator<T>
  private _pad: long := 0L;
  private _v: T;
  private _j: int := 0;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _j := _j + 1;
    return _j <= 3;
  end MoveNext;
  public property Current: T => _v;
end EnB;
public class Two<T>: IEnumerable<T>
  private _v: T;
  private _k: int;
  public constructor(v: T, k: int) _v := v; _k := k; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    if _k = 0 then return new EnA<T>(_v); end if;
    return new EnB<T>(_v);
  end GetEnumerator;
end Two;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      for var k in 0..<2 do
        using var n := new Two<string>("abc", k);
        for var x in n do acc := acc + x.Length; end;
      end for;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL",
        "3000\n");
}
