// fix #9899 — a `for var x in src` over a GENERIC user class that implements
// `IEnumerable<E>` bound the loop variable at the class's OWN first type
// argument instead of at the implemented interface's element type `E`.
//
// WHAT THE DOCUMENTS REQUIRE. spec §29.2 (v0.360): "When `source` is typed as
// `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance), the
// desugaring is ... `var x := __enumerator.Current;`" — the loop variable is
// the `T` of the `IEnumerable<T>` the source implements, and spec §14.1 reads
// that `T` at the source's instantiation (a generic base `Base<T>:
// IEnumerable<T>` reached as `Base<int>` iterates `int`, not `T`). spec §21.4:
// the loop variable's annotation "must match or be implicitly convertible
// from the source's element type". A `GSrc<T>: IEnumerable<int>` at
// `GSrc<string>` is therefore a sequence of `int`.
//
// THE MECHANISM. sema's `for` handler read `genericArgs[0]` of ANY Named
// source with generic arguments (the shortcut for `Array<T>`, `Set<T>`, ...),
// so a user class `GSrc<K, V>: IEnumerable<V>` iterated `K`, and
// `GSrc<T>: IEnumerable<int>` at `GSrc<string>` iterated `string`: the legal
// `n := n + x` was refused, and the illegal `s := s + x` (`x` is an `int`)
// was ACCEPTED. A non-generic subclass `S: GBase<int>` of
// `GBase<T>: IEnumerable<T>` read the ERASED `GetEnumerator` return type
// (`T`, unsubstituted).
//
// SCOPE. The run rows pick shapes whose ENUMERATOR is not a generic class
// instantiated at a non-`int` type: a for-in over a generic user
// `Gen<string>: IEnumerable<string>` drives the erased template in codegen
// (#9838, a separate open codegen defect), so the `string`/`Array<string>`
// element shapes are pinned by their sema diagnostics instead.
//
// THE ORACLE is the RUN, stdout pinned, 200 iterations under the heap-using
// enumerators (the AOT harness runs the program under LeakSanitizer).
// Controls that are green on the base (a `GSrc<T>: IEnumerable<T>` read at its
// own instantiation, the §5 terminals) are in the lane's corpus candidates,
// not here.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long allocs = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long bytes = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
                  << bytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(allocs, 0ull);
    BEZEL_EXPECT_EQ(bytes, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// Enumerators and the generic sources the rows iterate.
const char* kDecls = R"BZL(
module P9899;
import System;
import System.Collections;
public class EnI: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnI;
public class EnV<V>: IEnumerator<V>
  private _i: int := 0;
  private _v: V;
  public constructor(v: V) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: V => _v;
end EnV;
public class EnArr<T>: IEnumerator<Array<T>>
  private _i: int := 0;
  private owned _a: Array<T>;
  public constructor(tag: T)
    _a := new Array<T>();
    _a.Add(tag);
    _a.Add(tag);
  end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: Array<T> => _a;
end EnArr;
public class GSrc<T>: IEnumerable<int>
  private _tag: T;
  public constructor(tag: T) _tag := tag; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new EnI();
  end GetEnumerator;
end GSrc;
public class GArr<T>: IEnumerable<Array<T>>
  private _tag: T;
  public constructor(tag: T) _tag := tag; end constructor;
  public method GetEnumerator(): owned IEnumerator<Array<T>>
    return new EnArr<T>(_tag);
  end GetEnumerator;
end GArr;
public class GKV<K, V>: IEnumerable<V>
  private _v: V;
  public constructor(k: K, v: V) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<V>
    return new EnV<V>(_v);
  end GetEnumerator;
end GKV;
public class GBase<T>: IEnumerable<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new EnV<T>(_v);
  end GetEnumerator;
end GBase;
public class GMid<A, B>: GBase<B>
  public constructor(v: B) base(v); end constructor;
end GMid;
public class SInt: GBase<int>
  public constructor(v: int) base(v); end constructor;
end SInt;
public interface IGen<T>: IEnumerable<int>
end IGen;
public class GImpl<T>: IGen<T>
  private _tag: T;
  public constructor(tag: T) _tag := tag; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new EnI();
  end GetEnumerator;
end GImpl;
)BZL";

}  // namespace

// The issue's repro: `GSrc<string>` implements `IEnumerable<int>`, so `x` is an
// `int` and `n + x` is legal. RED on the base: refused ("`+` requires both
// operands to be `string`"). GREEN with the fix: 6, then the 200x checksum
// 200 * 6 = 1200.
BEZEL_TEST(for_in_user_enumerable_element_type_9899,
           generic_class_implementing_ienumerable_int_binds_int_not_its_own_argument) {
    expectClean(runAotChecked(std::string(kDecls) + R"BZL(
public class Program
  public static method Main(): int
    using var a: GSrc<string> := new GSrc<string>("x");
    var n := 0;
    for var x in a do n := n + x; end for;
    Console.WriteLine(n);
    var acc := 0;
    for var i in 0..<200 do
      using var b: GSrc<string> := new GSrc<string>("y");
      for var x in b do acc := acc + x; end for;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        "6\n1200\n");
}

// `GArr<T>: IEnumerable<Array<T>>` at `GArr<string>`: the element is
// `Array<string>` (spec §14.1 substitutes INSIDE the element type). The sema
// diagnostic for the non-convertible initializer names the element's own head
// `Array`. RED on the base: `x` is bound at `string`, so the diagnostic names
// `string` and never the `Array`.
BEZEL_TEST(for_in_user_enumerable_element_type_9899,
           ienumerable_of_array_of_t_substitutes_inside_the_element) {
    auto r = runAot(std::string(kDecls) + R"BZL(
public class Program
  public static method Main(): int
    using var g: GArr<string> := new GArr<string>("xy");
    for var x in g do var n: int := x; end for;
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the built-in type `Array` is a heap reference"));
}

// `GKV<K, V>: IEnumerable<V>` at `GKV<string, int>`: the element is the SECOND
// argument, `int` (not `K = string`). RED on the base: `x` is a `string`, so
// `n + x` is refused. GREEN: 3 * 5 = 15, 200x -> 3000.
BEZEL_TEST(for_in_user_enumerable_element_type_9899,
           two_parameter_class_iterates_the_implemented_element_not_the_first_argument) {
    expectClean(runAotChecked(std::string(kDecls) + R"BZL(
public class Program
  public static method Main(): int
    using var a: GKV<string, int> := new GKV<string, int>("k", 5);
    var n := 0;
    for var x in a do n := n + x; end for;
    Console.WriteLine(n);
    var acc := 0;
    for var i in 0..<200 do
      using var b: GKV<string, int> := new GKV<string, int>("k", 5);
      for var x in b do acc := acc + x; end for;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        "15\n3000\n");
}

// The REJECT twin of the row above: `GKV<int, string>`'s element is `string`,
// so `var n: int := x` is the §5.1 refusal. RED on the base: `x` is bound at
// `K = int`, the program COMPILES (a silent acceptance).
BEZEL_TEST(for_in_user_enumerable_element_type_9899,
           two_parameter_class_string_element_is_not_assignable_to_int) {
    auto r = runAot(std::string(kDecls) + R"BZL(
public class Program
  public static method Main(): int
    using var a: GKV<int, string> := new GKV<int, string>(7, "hello");
    for var x in a do var n: int := x; end for;
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the initializer for `n` has a type that is not implicitly "
           "convertible to the target type (\xC2\xA7""5.1)"));
}

// A non-generic subclass `SInt: GBase<int>` of `GBase<T>: IEnumerable<T>`: the
// element is `int` (the base's `T` read at `GBase<int>`, §14.1), not the erased
// `T`. And a generic class that renames its parameters, `GMid<A, B>:
// GBase<B>` at `GMid<string, int>`: the instantiation composes down the chain
// to `int`, not the first argument `string`. RED on the base: the loop
// variables are bound at `T` / `string`. GREEN: 3 * (7 + 9) = 48, 200x -> 9600.
BEZEL_TEST(for_in_user_enumerable_element_type_9899,
           subclass_and_generic_chain_read_the_base_at_its_instantiation) {
    expectClean(runAotChecked(std::string(kDecls) + R"BZL(
public class Program
  public static method Main(): int
    using var s: SInt := new SInt(7);
    using var m: GMid<string, int> := new GMid<string, int>(9);
    var n := 0;
    for var x in s do n := n + x; end for;
    for var x in m do n := n + x; end for;
    Console.WriteLine(n);
    var acc := 0;
    for var i in 0..<200 do
      using var b: SInt := new SInt(7);
      using var c: GMid<string, int> := new GMid<string, int>(9);
      for var x in b do acc := acc + x; end for;
      for var x in c do acc := acc + x; end for;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        "48\n9600\n");
}

// A user INTERFACE `IGen<T>: IEnumerable<int>` at `IGen<string>`: `int`
// elements (spec §29.2 "implements ... through inheritance"). RED on the
// base: `x` is a `string`. GREEN: 6, 200x -> 1200.
BEZEL_TEST(for_in_user_enumerable_element_type_9899,
           generic_interface_extending_ienumerable_int_binds_int) {
    expectClean(runAotChecked(std::string(kDecls) + R"BZL(
public class Program
  public static method Main(): int
    using var a: IGen<string> := new GImpl<string>("x");
    var n := 0;
    for var x in a do n := n + x; end for;
    Console.WriteLine(n);
    var acc := 0;
    for var i in 0..<200 do
      using var b: IGen<string> := new GImpl<string>("y");
      for var x in b do acc := acc + x; end for;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        "6\n1200\n");
}

// The REJECT twin: `x` is an `int`, so concatenating it onto a `string` is the
// §4.6 refusal. RED on the base: the program COMPILES (the loop variable was
// bound at `string`, so `s + x` was admitted) — a silent acceptance. GREEN:
// rejected at the `s + x` expression, naming the §4.6 rule.
BEZEL_TEST(for_in_user_enumerable_element_type_9899,
           string_concatenation_of_the_int_element_is_rejected) {
    auto r = runAot(std::string(kDecls) + R"BZL(
public class Program
  public static method Main(): int
    using var a: GSrc<string> := new GSrc<string>("x");
    var s := "";
    for var x in a do s := s + x; end for;
    Console.WriteLine(s);
    return 0;
  end Main;
end Program;
)BZL");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`+` requires both operands to be `string`"));
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(r, "internal:"));
}
