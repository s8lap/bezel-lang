// Regression tests for issues #9935 and #9838 -- a `for` over a user GENERIC
// class `Gen<T>: IEnumerable<T>` read at `T = string` drove the ERASED
// (`T -> i32`) `GetEnumerator` / `MoveNext` / `Current`, so every string
// element printed as `0`.
//
// WHAT THE DOCUMENTS REQUIRE: spec §29.2 (v0.361): the loop variable is the
// `IEnumerable`'s element `E`, here `string`, and the loop drives the
// enumerator `GetEnumerator()` returned; spec §14.1 / §14.2: `Gen<string>` is
// the instantiation whose `T` is `string` throughout (`GetEnumerator`, the
// enumerator class's `MoveNext` and `Current`).
//
// THE DEFECT: `lowerIEnumerableFor` called the source's `GetEnumerator`, the
// enumerator's `MoveNext` and its `Current` through the erased template, and
// sized the loop variable from the template's `T -> i32` `Current`. THE FIX:
// the loop takes the source's instantiation (the one `wrapUserClassAsIEnumerable`
// already drives for the stdlib §5 operators, #9810) and builds the trio at
// it. Both rows are RED on the base (r30-c1 @ de3cd8db0): the base prints `0`
// for each string element.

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

// #9935's repro: `GSrc<int>` and `GSrc<string>` iterated with an annotated and
// an unannotated loop variable. Base: `0`, `0`, `12` (the string elements
// print as `0`).
BEZEL_TEST(for_in_user_generic_source_9935, gsrc_string_annotated_and_unannotated) {
    expectClean(R"BZL(
module P;
import System;
import System.Collections;
public class EnT<T>: IEnumerator<T>
  private _v: T;
  private _i: int := 0;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _v;
end EnT;
public class GSrc<T>: IEnumerable<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new EnT<T>(_v);
  end GetEnumerator;
end GSrc;
public class Program
  public static method Main(): int
    using var g1 := new GSrc<int>(5);
    using var g2 := new GSrc<string>("s");
    var n := 0;
    for var x: int in g1 do n := n + x; end for;
    for var x: string in g2 do Console.WriteLine(x); end for;
    for var x in g2 do Console.WriteLine(x); end for;
    for var x: long in g1 do n := n + 1; end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
)BZL",
        "s\ns\ns\ns\n12\n");
}

// #9838's repro (a `GEn<T>` enumerator with a `Current` property, three
// elements), then 200x with a class element, a `string?` element and an early
// `break`, under ASan/LSan: no leak and no use-after-free from the
// instantiated enumerator object. Base: `0` three times.
BEZEL_TEST(for_in_user_generic_source_9935, gen_string_class_nullable_elements_200x) {
    expectClean(R"BZL(
module M;
public class Node
  public readonly Id: int;
  public constructor(id: int) Id := id; end constructor;
end Node;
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
public class Program
  public static method Main(): int
    using var s := new Gen<string>("ab");
    for var x in s do Console.WriteLine(x); end;
    var acc := 0;
    for var i in 0..<200 do
      using var n := new Node(i);
      using var g := new Gen<Node>(n);
      for var x in g do acc := acc + x.Id - i + 1; end;
      using var t := new Gen<string>("abc");
      for var x in t do acc := acc + x.Length; end;
      for var x in t do break; end;
      using var q := new Gen<string?>(null);
      for var x in q do if x = null then acc := acc + 1; end; end;
      using var l := new Gen<long>(5000000000L);
      for var x in l do if x = 5000000000L then acc := acc + 1; end; end;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL",
        "ab\nab\nab\n3600\n");
}
