// Regression tests for issue #9858 -- a user `IEnumerable<T>` source whose
// `GetEnumerator` can return MORE THAN ONE enumerator class (two `return`
// statements, a conditional expression, an enumerator subclass, a delegating
// `return other.GetEnumerator()`) was still driven through ONE statically
// guessed class, and ran silently wrong whenever a decoy enumerator class
// existed in the module. Follow-up to #9841, which made the single-class case
// exact.
//
// WHAT THE DOCUMENTS REQUIRE (stdlib §5, §29.11; spec §14.2, v0.360): a `for`-in
// or a stdlib §5 terminal over an `IEnumerable<T>` drives the enumerator its
// `GetEnumerator` returns, through that object's own `IEnumerator<T>`
// implementation.
//
// THE FIX: the codegen computes the set of classes the returned object can be
// (`possibleEnumeratorClasses`); with one it drives that class directly, with
// two or more it tells them apart at run time by the object's type descriptor
// (`emitEnumeratorClassSwitch`) in the per-source wrapper and in the concrete
// `for`-in. Every row below is RED on the base (r30-c1 @ 54fdae2e5) and GREEN
// after; the base output is quoted on each row.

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

// The issue's repro (p1_two_returns): two `return`s of different classes. Base
// printed 30 30 2 2 (EnB driven for both sources).
BEZEL_TEST(user_source_multi_enumerator_class_9858, two_returns_issue_repro) {
    const std::string p =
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
        "public class EnB: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 2;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i * 10;\n"
        "end EnB;\n"
        "public class Src: IEnumerable<int>\n"
        "  private _useB: bool;\n"
        "  public constructor(b: bool) _useB := b; end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    if _useB then\n"
        "      return new EnB();\n"
        "    end;\n"
        "    return new EnA();\n"
        "  end GetEnumerator;\n"
        "end Src;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var a: IEnumerable<int> := new Src(false);\n"
        "    var b: IEnumerable<int> := new Src(true);\n"
        "    Console.WriteLine(a.Sum());\n"
        "    Console.WriteLine(b.Sum());\n"
        "    Console.WriteLine(a.Count());\n"
        "    Console.WriteLine(b.Count());\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "6\n30\n3\n2\n");
}

// An enumerator SUBCLASS that inherits MoveNext, and a conditional choosing
// between a class and its subclass, with two decoys. Base printed 6 6 0 0 6 6.
BEZEL_TEST(user_source_multi_enumerator_class_9858, subclass_local_helper_iface_and_conditional_forms_with_decoys) {
    const std::string p =
        "module Conf;\n"
        "public class Decoy: IEnumerator<int>\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool return false; end MoveNext;\n"
        "  public property Current: int => 999;\n"
        "end Decoy;\n"
        "public class EnA: IEnumerator<int>\n"
        "  protected _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public virtual property Current: int => _i;\n"
        "end EnA;\n"
        "public class EnSub: EnA\n"
        "  public constructor() end constructor;\n"
        "  public override property Current: int => _i * 100;\n"
        "end EnSub;\n"
        "public class Decoy2: IEnumerator<int>\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool return false; end MoveNext;\n"
        "  public property Current: int => 888;\n"
        "end Decoy2;\n"
        "public class SrcLocal: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    var e := new EnA();\n"
        "    return e;\n"
        "  end GetEnumerator;\n"
        "end SrcLocal;\n"
        "public class SrcHelper: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  private method Make(): owned EnA\n"
        "    return new EnA();\n"
        "  end Make;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    return Make();\n"
        "  end GetEnumerator;\n"
        "end SrcHelper;\n"
        "public class SrcSub: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new EnSub();\n"
        "  end GetEnumerator;\n"
        "end SrcSub;\n"
        "public class SrcIface: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    var e: IEnumerator<int> := new EnA();\n"
        "    return e;\n"
        "  end GetEnumerator;\n"
        "end SrcIface;\n"
        "public class SrcCond: IEnumerable<int>\n"
        "  private _b: bool;\n"
        "  public constructor(b: bool) _b := b; end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    return (if _b then new EnA() else new EnSub());\n"
        "  end GetEnumerator;\n"
        "end SrcCond;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var a: IEnumerable<int> := new SrcLocal();\n"
        "    Console.WriteLine(a.Sum());\n"
        "    var b: IEnumerable<int> := new SrcHelper();\n"
        "    Console.WriteLine(b.Sum());\n"
        "    var c: IEnumerable<int> := new SrcSub();\n"
        "    Console.WriteLine(c.Sum());\n"
        "    var d: IEnumerable<int> := new SrcIface();\n"
        "    Console.WriteLine(d.Sum());\n"
        "    var e: IEnumerable<int> := new SrcCond(true);\n"
        "    Console.WriteLine(e.Sum());\n"
        "    var f: IEnumerable<int> := new SrcCond(false);\n"
        "    Console.WriteLine(f.Sum());\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "6\n6\n600\n6\n6\n600\n");
}

// A DELEGATING source (`return _s.GetEnumerator()`) beside an
// `IEnumerator<string>` decoy. Base failed IR verification (`ret ptr` in an
// i32 function: the scan drove the string decoy).
BEZEL_TEST(user_source_multi_enumerator_class_9858, delegating_source_with_string_decoy) {
    const std::string p =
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
        "public class Dec: IEnumerator<string>\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool return false; end MoveNext;\n"
        "  public property Current: string => \"\";\n"
        "end Dec;\n"
        "public class Wrap: IEnumerable<int>\n"
        "  private owned _s: SrcA;\n"
        "  public constructor() _s := new SrcA(); end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    return _s.GetEnumerator();\n"
        "  end GetEnumerator;\n"
        "end Wrap;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var w: IEnumerable<int> := new Wrap();\n"
        "    Console.WriteLine(w.Sum());\n"
        "    Console.WriteLine(w.Count());\n"
        "    var n := 0;\n"
        "    for var x in w do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "6\n3\n6\n");
}

// A `for`-in over the CONCRETE source class (the statement path, not the
// wrapper), including a `break`; each returned enumerator is disposed through
// its own class. Base printed `dtor EnA 30 dtor EnB 30 dtor EnA 30`.
BEZEL_TEST(user_source_multi_enumerator_class_9858, for_in_over_concrete_source_disposes_the_returned_class) {
    const std::string p =
        "module Conf;\n"
        "public class Decoy: IEnumerator<int>\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool return false; end MoveNext;\n"
        "  public property Current: int => 999;\n"
        "end Decoy;\n"
        "public class EnA: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i;\n"
        "  destructor\n"
        "    Console.WriteLine(\"dtor EnA\");\n"
        "  end destructor;\n"
        "end EnA;\n"
        "public class EnB: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 2;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i * 10;\n"
        "  destructor\n"
        "    Console.WriteLine(\"dtor EnB\");\n"
        "  end destructor;\n"
        "end EnB;\n"
        "public class Src: IEnumerable<int>\n"
        "  private _useB: bool;\n"
        "  public constructor(b: bool) _useB := b; end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    if _useB then\n"
        "      return new EnB();\n"
        "    end;\n"
        "    return new EnA();\n"
        "  end GetEnumerator;\n"
        "end Src;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var n := 0;\n"
        "    for var x in new Src(false) do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "    var s := new Src(true);\n"
        "    n := 0;\n"
        "    for var x in s do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "    var t := new Src(false);\n"
        "    n := 0;\n"
        "    for var x in t do\n"
        "      if x = 2 then break; end;\n"
        "      n := n + x;\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "dtor EnA\n6\ndtor EnB\n30\ndtor EnA\n1\n");
}

// `IEnumerator<string>` arms, one of which throws mid-drain, beside an int
// decoy, 200x. Base: heap-buffer-overflow in the SB `Current` getter read
// through the SA layout.
BEZEL_TEST(user_source_multi_enumerator_class_9858, string_current_throw_mid_drain_200x) {
    const std::string p =
        "module Conf;\n"
        "public class SA: IEnumerator<string>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: string => \"a\";\n"
        "end SA;\n"
        "public class SB: IEnumerator<string>\n"
        "  private _i: int := 0;\n"
        "  private _name: string;\n"
        "  public constructor(n: string) _name := n; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    if _i = 2 then\n"
        "      throw new InvalidOperationException(\"boom\");\n"
        "    end;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: string => _name;\n"
        "end SB;\n"
        "public class Decoy: IEnumerator<int>\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool return false; end MoveNext;\n"
        "  public property Current: int => 7;\n"
        "end Decoy;\n"
        "public class Src: IEnumerable<string>\n"
        "  private _useB: bool;\n"
        "  public constructor(b: bool) _useB := b; end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<string>\n"
        "    if _useB then\n"
        "      return new SB(\"b\");\n"
        "    end;\n"
        "    return new SA();\n"
        "  end GetEnumerator;\n"
        "end Src;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    var caught := 0;\n"
        "    for var k in 0..<200 do\n"
        "      var a: IEnumerable<string> := new Src(false);\n"
        "      total := total + a.Count();\n"
        "      var b: IEnumerable<string> := new Src(true);\n"
        "      try\n"
        "        total := total + b.Count();\n"
        "      catch\n"
        "        var e: InvalidOperationException => caught := caught + 1;\n"
        "      end;\n"
        "      var s := \"\";\n"
        "      for var x in new Src(false) do s := s + x; end for;\n"
        "      if s = \"aaa\" then total := total + 1; end;\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "    Console.WriteLine(caught);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "800\n200\n");
}

// Ownership shape, 200x: enumerators owning a class field, terminals and
// `for`-in (with `break`) over both arms. Base printed 20800.
BEZEL_TEST(user_source_multi_enumerator_class_9858, ownership_loop_200x) {
    const std::string p =
        "module Conf;\n"
        "public class Box\n"
        "  public constructor() end constructor;\n"
        "end Box;\n"
        "public class Decoy: IEnumerator<int>\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool return false; end MoveNext;\n"
        "  public property Current: int => 999;\n"
        "end Decoy;\n"
        "public class EnA: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  private owned _box: Box;\n"
        "  public constructor() _box := new Box(); end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i;\n"
        "  destructor\n"
        "  end destructor;\n"
        "end EnA;\n"
        "public class EnB: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  private owned _box: Box;\n"
        "  public constructor() _box := new Box(); end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 2;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i * 10;\n"
        "  destructor\n"
        "  end destructor;\n"
        "end EnB;\n"
        "public class Src: IEnumerable<int>\n"
        "  private _useB: bool;\n"
        "  public constructor(b: bool) _useB := b; end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    if _useB then\n"
        "      return new EnB();\n"
        "    end;\n"
        "    return new EnA();\n"
        "  end GetEnumerator;\n"
        "end Src;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var a: IEnumerable<int> := new Src(false);\n"
        "      var b: IEnumerable<int> := new Src(true);\n"
        "      total := total + a.Sum() + b.Sum() + a.Count() + b.Count();\n"
        "      for var x in new Src(i mod 2 = 0) do total := total + x; end for;\n"
        "      for var x in new Src(true) do\n"
        "        if x = 20 then break; end;\n"
        "        total := total + x;\n"
        "      end for;\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "13800\n");
}
