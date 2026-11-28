// Regression tests for issue #9841 -- a stdlib §5 drain (`Count`, `Aggregate`,
// ...) over a user `IEnumerable<T>` whose `GetEnumerator` returns a user class
// implementing `IEnumerator<T>` drove the WRONG enumerator class whenever the
// module declared more than one such class.
//
// WHAT THE DOCUMENTS REQUIRE (stdlib §5, §29.11; spec §14.2, v0.360): a
// terminal over an `IEnumerable<T>` drives the enumerator its `GetEnumerator`
// returns, and a class implementing `IEnumerator<T>` is driven through its own
// `MoveNext` / `Current`.
//
// THE DEFECT: `GetEnumerator(): IEnumerator<T>` names no class, so the per-
// source wrapper resolved the enumerator by a STRUCTURAL scan ("any class with
// MoveNext + Current") and keyed/drove whichever matched last (or first, for a
// `for`-in). A drain inside `Outer.MoveNext` over an `InnerSrc` whose
// enumerator is `Inner` therefore called `Outer$MoveNext` (stack overflow), an
// int inner under a long outer read the wrong layout (heap-buffer-overflow),
// and `Current: long` under an `i32` template failed IR verification. Every
// row below is RED on the base and GREEN after.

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

std::string replaceAll(std::string s, const std::string& from,
                       const std::string& to) {
    for (std::size_t p = 0; (p = s.find(from, p)) != std::string::npos;
         p += to.size())
        s.replace(p, from.size(), to);
    return s;
}

// A nested drain: `Outer.MoveNext` drains an `InnerSrc` (element IE) whose
// enumerator `Inner` is a DIFFERENT class; `Outer` itself enumerates OE. The
// inner stops after 3 elements (or throws at the 3rd MoveNext when THROW).
std::string nested(const std::string& ie, const std::string& oe, bool doThrow) {
    std::string p =
        "module Conf;\n"
        "public class Inner: IEnumerator<@IE>\n"
        "  private _i: @IT := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n";
    if (doThrow)
        p += "    if _i = 2 then throw new InvalidOperationException(\"inner\"); end;\n";
    p += "    _i := _i + 1;\n"
         "    return _i <= 3;\n"
         "  end MoveNext;\n"
         "  public property Current: @IE => @ICUR;\n"
         "end Inner;\n"
         "public class InnerSrc: IEnumerable<@IE>\n"
         "  public constructor() end constructor;\n"
         "  public method GetEnumerator(): owned IEnumerator<@IE>\n"
         "    return new Inner();\n"
         "  end GetEnumerator;\n"
         "end InnerSrc;\n"
         "public class Outer: IEnumerator<@OE>\n"
         "  private _i: @OT := 0;\n"
         "  public constructor() end constructor;\n"
         "  public method MoveNext(): bool\n"
         "    var s: IEnumerable<@IE> := new InnerSrc();\n"
         "    _i := _i + s.Count();\n"
         "    return _i < 10;\n"
         "  end MoveNext;\n"
         "  public property Current: @OE => @OCUR;\n"
         "end Outer;\n"
         "public class OuterSrc: IEnumerable<@OE>\n"
         "  public constructor() end constructor;\n"
         "  public method GetEnumerator(): owned IEnumerator<@OE>\n"
         "    return new Outer();\n"
         "  end GetEnumerator;\n"
         "end OuterSrc;\n"
         "public class Program\n"
         "  public static method Main()\n"
         "    var caught := 0;\n"
         "    var total := 0;\n"
         "    for var i in 0..<200 do\n"
         "      var v: IEnumerable<@OE> := new OuterSrc();\n"
         "      try\n"
         "        total := total + v.Count();\n"
         "      catch\n"
         "        var e: InvalidOperationException => caught := caught + 1;\n"
         "      end;\n"
         "    end for;\n"
         "    Console.WriteLine(caught);\n"
         "    Console.WriteLine(total);\n"
         "  end Main;\n"
         "end Program;\n";
    auto cur = [](const std::string& t) -> std::string {
        if (t == "string") return "\"x\"";
        return "_i";
    };
    auto fld = [](const std::string& t) -> std::string {
        return t == "long" ? "long" : "int";
    };
    p = replaceAll(p, "@IT", fld(ie));
    p = replaceAll(p, "@OT", fld(oe));
    p = replaceAll(p, "@ICUR", cur(ie));
    p = replaceAll(p, "@OCUR", cur(oe));
    p = replaceAll(p, "@IE", ie);
    p = replaceAll(p, "@OE", oe);
    return p;
}

}  // namespace

// The issue's repro (int inner, int outer): the wrapper drove `Outer$MoveNext`
// (stack overflow under ASan).
BEZEL_TEST(nested_user_enumerator_drain_9841, int_inner_int_outer_no_throw) {
    expectClean(nested("int", "int", false), "0\n600\n");
}

BEZEL_TEST(nested_user_enumerator_drain_9841, int_inner_int_outer_throw_mid_drain) {
    expectClean(nested("int", "int", true), "200\n0\n");
}

// An int inner under a LONG outer (heap-buffer-overflow on the base) and the
// `Current: long` IR-verifier failure.
BEZEL_TEST(nested_user_enumerator_drain_9841, int_inner_long_outer_no_throw) {
    expectClean(nested("int", "long", false), "0\n600\n");
}

BEZEL_TEST(nested_user_enumerator_drain_9841, int_inner_long_outer_throw_mid_drain) {
    expectClean(nested("int", "long", true), "200\n0\n");
}

BEZEL_TEST(nested_user_enumerator_drain_9841, string_inner_int_outer_no_throw) {
    expectClean(nested("string", "int", false), "0\n600\n");
}

BEZEL_TEST(nested_user_enumerator_drain_9841, string_inner_string_outer_throw_mid_drain) {
    expectClean(nested("string", "string", true), "200\n0\n");
}

BEZEL_TEST(nested_user_enumerator_drain_9841, long_inner_int_outer_no_throw) {
    expectClean(nested("long", "int", false), "0\n600\n");
}

// NON-NESTED: a module declaring two user enumerator classes of different
// element types (the shape reported on #9841's comment). The `Aggregate` over
// `SeqI` failed IR verification (`ret ptr` in an i32 function) and the
// concrete-class `for`-in picked the FIRST structural match. Both sources are
// driven by `Count`/`Aggregate` and by `for`-in.
BEZEL_TEST(nested_user_enumerator_drain_9841, two_enumerator_classes_non_nested) {
    const char* prog =
        "module Conf;\n"
        "public class EnI: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  private _v: int;\n"
        "  public constructor(v: int) _v := v; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _v;\n"
        "end EnI;\n"
        "public class SeqI: IEnumerable<int>\n"
        "  private _v: int;\n"
        "  public constructor(v: int) _v := v; end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new EnI(_v);\n"
        "  end GetEnumerator;\n"
        "end SeqI;\n"
        "public class EnS: IEnumerator<string>\n"
        "  private _i: int := 0;\n"
        "  private _v: string;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: string => _v;\n"
        "end EnS;\n"
        "public class SeqS: IEnumerable<string>\n"
        "  private _v: string;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<string>\n"
        "    return new EnS(_v);\n"
        "  end GetEnumerator;\n"
        "end SeqS;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var t := 0;\n"
        "    var cs := 0;\n"
        "    var fi := 0;\n"
        "    var fs := \"\";\n"
        "    for var i in 0..<200 do\n"
        "      using var a := new SeqI(4);\n"
        "      t := t + a.Aggregate(0, lambda(acc, x) => acc + x);\n"
        "      using var b := new SeqS(\"ab\");\n"
        "      cs := cs + b.Count();\n"
        "      if i = 0 then\n"
        "        for var x in a do fi := fi + x; end for;\n"
        "        for var y in b do fs := fs + y; end for;\n"
        "      end;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    Console.WriteLine(cs);\n"
        "    Console.WriteLine(fi);\n"
        "    Console.WriteLine(fs);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(prog, "2400\n600\n12\nababab\n");
}

namespace {
const char* kInnerAB =
    "module Conf;\n"
    "public class EnA: IEnumerator<int>\n"
    "  private _i: int := 0;\n"
    "  public constructor() end constructor;\n"
    "  public method MoveNext(): bool\n"
    "    _i := _i + 1;\n"
    "    return _i <= 3;\n"
    "  end MoveNext;\n"
    "  public property Current: int => _i;\n"
    "end EnA;\n"
    "public class SrcA: IEnumerable<int>\n"
    "  public constructor() end constructor;\n"
    "  public method GetEnumerator(): owned IEnumerator<int>\n"
    "    return new EnA();\n"
    "  end GetEnumerator;\n"
    "end SrcA;\n"
    "public class EnB: IEnumerator<int>\n"
    "  private _i: int := 0;\n"
    "  public constructor() end constructor;\n"
    "  public method MoveNext(): bool\n"
    "    _i := _i + 1;\n"
    "    return _i <= 2;\n"
    "  end MoveNext;\n"
    "  public property Current: int => _i * 10;\n"
    "end EnB;\n"
    "public class SrcB: IEnumerable<int>\n"
    "  public constructor() end constructor;\n"
    "  public method GetEnumerator(): owned IEnumerator<int>\n"
    "    return new EnB();\n"
    "  end GetEnumerator;\n"
    "end SrcB;\n";

const char* kDriver =
    "public class Program\n"
    "  public static method Main()\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      var v: IEnumerable<int> := new OuterSrc();\n"
    "      total := total + v.Sum();\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
}  // namespace

// Two DIFFERENT inner enumerator classes drained in ONE `Outer.MoveNext`.
// SrcA yields 1,2,3 (sum 6), SrcB yields 10,20 (sum 30); Outer yields 36, 72.
BEZEL_TEST(nested_user_enumerator_drain_9841, two_inner_classes_in_one_movenext) {
    std::string prog = std::string(kInnerAB) +
        "public class Outer: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    var a: IEnumerable<int> := new SrcA();\n"
        "    var b: IEnumerable<int> := new SrcB();\n"
        "    _i := _i + a.Sum() + b.Sum();\n"
        "    return _i < 100;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i;\n"
        "end Outer;\n"
        "public class OuterSrc: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new Outer();\n"
        "  end GetEnumerator;\n"
        "end OuterSrc;\n" + kDriver;
    expectClean(prog, "21600\n");
}

// The nested drain sits in the enumerator's `Current` getter. Outer yields
// 1+6, 2+6, 3+6 (SrcA sums to 6): total 24 per pass.
BEZEL_TEST(nested_user_enumerator_drain_9841, nested_drain_in_current_getter) {
    std::string prog = std::string(kInnerAB) +
        "public class Outer: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: int\n"
        "    get => do\n"
        "      var a: IEnumerable<int> := new SrcA();\n"
        "      return _i + a.Sum();\n"
        "    end;\n"
        "  end Current;\n"
        "end Outer;\n"
        "public class OuterSrc: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new Outer();\n"
        "  end GetEnumerator;\n"
        "end OuterSrc;\n" + kDriver;
    expectClean(prog, "4800\n");
}

// The nested drain sits in the OUTER source's `GetEnumerator`: it counts SrcB
// (2 elements) and hands that count to the Outer enumerator, which yields 1,2.
BEZEL_TEST(nested_user_enumerator_drain_9841, nested_drain_in_get_enumerator) {
    std::string prog = std::string(kInnerAB) +
        "public class Outer: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  private _n: int;\n"
        "  public constructor(n: int) _n := n; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= _n;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i;\n"
        "end Outer;\n"
        "public class OuterSrc: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    var b: IEnumerable<int> := new SrcB();\n"
        "    return new Outer(b.Count());\n"
        "  end GetEnumerator;\n"
        "end OuterSrc;\n" + kDriver;
    expectClean(prog, "600\n");
}

// A GENERIC source (#9810 / #9844) with decoy enumerator classes declared on
// both sides of it: the wrapper must still drive `GEnum<T>`.
BEZEL_TEST(nested_user_enumerator_drain_9841, generic_source_with_decoy_enumerators) {
    const char* prog =
        "module Conf;\n"
        "public class DecA: IEnumerator<int>\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool return false; end MoveNext;\n"
        "  public property Current: int => 0;\n"
        "end DecA;\n"
        "public class GEnum<T>: IEnumerator<T>\n"
        "  private _i: int := 0;\n"
        "  private _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: T => _v;\n"
        "end GEnum;\n"
        "public class Gen<T>: IEnumerable<T>\n"
        "  private _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<T>\n"
        "    return new GEnum<T>(_v);\n"
        "  end GetEnumerator;\n"
        "end Gen;\n"
        "public class DecB: IEnumerator<string>\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool return false; end MoveNext;\n"
        "  public property Current: string => \"\";\n"
        "end DecB;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var t := 0;\n"
        "    var c := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var g: IEnumerable<int> := new Gen<int>(7);\n"
        "      t := t + g.Sum();\n"
        "      var h: IEnumerable<string> := new Gen<string>(\"ab\");\n"
        "      c := c + h.Count();\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    Console.WriteLine(c);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(prog, "4200\n600\n");
}
