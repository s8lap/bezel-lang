// Regression tests for issue #9907 -- a GENERIC class anywhere in an
// enumerator's chain emptied the candidate set of the `IEnumerable<T>` view
// and of the `for`-in over a user source, and every object `GetEnumerator`
// returned was then driven as ONE guessed class.
//
// WHAT THE DOCUMENTS REQUIRE: stdlib §5 and spec §29.2 / §29.11 (v0.360): a
// terminal or `for`-in drives the `MoveNext` / `Current` of the object
// `GetEnumerator` returned. Spec §14.2 (v0.360): each instantiation of a
// generic class is its own type, and a member inherited from a generic base
// runs at the bindings of the subclass's base clause.
//
// THE DEFECT: `possibleEnumeratorClasses` gave no set at all when a returned
// class was generic, when an open set saw a generic enumerator class, or when
// a candidate had a generic ancestor. The caller then fell back to one class
// (the structural scan, or the returned one) for every object: an unrelated
// `EnA` read through another class's members (ASan heap-buffer-overflow), or
// `En<int>`'s template driving an `EnA`. THE FIX: such a class is left out
// of the exact arms and the set is checked at run time. A returned
// instantiation (`new En<int>(..)`) and a non-generic leaf with a generic
// ancestor (`ConcG: AbsG<string>`) get an arm of their own: their
// descriptor, and `MoveNext` / `Current` built at their bindings. Any other
// instance is driven through the root it is an instance of (#9908), else
// traps. Every row below is RED on the base (r30-c1 @ 0a04ac3bb, re-proved @ 8f32cd0fb); the base
// result is quoted on each row.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

// `EnA` (the class the base guessed) and the abstract `AbsEn`, with `Counts`
// tallying every enumerator made and freed.
const char* const kHeader =
    "module Conf;\n"
    "public class Counts\n"
    "  public static made: int := 0;\n"
    "  public static freed: int := 0;\n"
    "end Counts;\n"
    "public class EnA: IEnumerator<int>\n"
    "  private _i: int := 0;\n"
    "  private _pad: string := \"pad\";\n"
    "  public constructor() Counts.made := Counts.made + 1; end constructor;\n"
    "  public method MoveNext(): bool\n"
    "    _i := _i + 1;\n"
    "    return _i <= 3;\n"
    "  end MoveNext;\n"
    "  public property Current: int => _i;\n"
    "  destructor\n"
    "    Counts.freed := Counts.freed + 1;\n"
    "  end destructor;\n"
    "end EnA;\n"
    "public abstract class AbsEn: IEnumerator<int>\n"
    "  protected _i: int := 0;\n"
    "  public constructor() Counts.made := Counts.made + 1; end constructor;\n"
    "  public method MoveNext(): bool\n"
    "    _i := _i + 1;\n"
    "    return _i <= 4;\n"
    "  end MoveNext;\n"
    "  public abstract readonly property Current: int;\n"
    "  destructor\n"
    "    Counts.freed := Counts.freed + 1;\n"
    "  end destructor;\n"
    "end AbsEn;\n";

// A `virtual` `GetEnumerator` returning the class under test for k = 1 and
// `EnA` for k = 2; each round prints `Sum Count First ToArray.Count
// view-for-in direct-for-in`, then the total and the made/freed tally.
// Per §29.2 (v0.366) an enumeration calls `GetEnumerator` once, so a round makes
// six enumerators; the conversion to `IEnumerable<int>` makes none. (It made one
// until #10009.)
std::string withSrc(const std::string& classes, const std::string& k1) {
    return std::string(kHeader) + classes +
        "public class Src: IEnumerable<int>\n"
        "  private _k: int;\n"
        "  public constructor(k: int) _k := k; end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<int>\n"
        "    if _k = 1 then return " + k1 + "; end if;\n"
        "    return new EnA();\n"
        "  end GetEnumerator;\n"
        "end Src;\n"
        "public class Program\n"
        "  private static method Line(d: IEnumerable<int>): string\n"
        "    var n := 0;\n"
        "    for var x in d do n := n + x; end for;\n"
        "    return d.Sum().ToString() + \" \" + d.Count().ToString() + \" \" +\n"
        "           d.First().ToString() + \" \" + d.ToArray().Count.ToString() +\n"
        "           \" \" + n.ToString();\n"
        "  end Line;\n"
        "  public static method Main()\n"
        "    var acc := 0;\n"
        "    for var r in 0..<200 do\n"
        "      for var k in 1..2 do\n"
        "        var s: Src := new Src(k);\n"
        "        var n := 0;\n"
        "        for var x in s do n := n + x; end for;\n"
        "        var d: IEnumerable<int> := new Src(k);\n"
        "        var l := Line(d);\n"
        "        if r = 0 then Console.WriteLine(l + \" \" + n.ToString()); end if;\n"
        "        acc := acc + n;\n"
        "      end for;\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    Console.WriteLine(Counts.made.ToString() + \" \" + Counts.freed.ToString() +\n"
        "                      \" \" + (Counts.made = Counts.freed).ToString());\n"
        "  end Main;\n"
        "end Program;\n";
}

void expectClean(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The issue's first repro: a generic abstract base `AbsG<T>` with a concrete,
// non-generic leaf `ConcG: AbsG<string>` (an arm of its own: its descriptor,
// `AbsG<string>.MoveNext`, its own `Current`). Base printed `6 3 1 3 6 6` on
// both rounds (`ConcG` driven as `EnA`; ASan: heap-buffer-overflow).
BEZEL_TEST(generic_enumerator_class_candidate_set_9907, generic_base_concrete_leaf_200x) {
    const std::string classes =
        "public abstract class AbsG<T>: IEnumerator<int>\n"
        "  protected _i: int := 0;\n"
        "  public constructor() Counts.made := Counts.made + 1; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 4;\n"
        "  end MoveNext;\n"
        "  public abstract readonly property Current: int;\n"
        "  destructor\n"
        "    Counts.freed := Counts.freed + 1;\n"
        "  end destructor;\n"
        "end AbsG;\n"
        "public class ConcG: AbsG<string>\n"
        "  public constructor() end constructor;\n"
        "  public override property Current: int => _i * 100;\n"
        "end ConcG;\n";
    expectClean(withSrc(classes, "new ConcG()"), "1000 4 100 4 1000 1000\n6 3 1 3 6 6\n201200\n2400 2400 True\n");
}

// The issue's second repro: a generic subclass `GEn<T>: AbsEn` returned as
// `GEn<string>`. Base printed `6 3 1 3 6 6` on both rounds.
BEZEL_TEST(generic_enumerator_class_candidate_set_9907, generic_subclass_of_abstract_root_200x) {
    const std::string classes =
        "public class GEn<T>: AbsEn\n"
        "  public constructor() end constructor;\n"
        "  public override property Current: int => _i * 100;\n"
        "end GEn;\n";
    expectClean(withSrc(classes, "new GEn<string>()"), "1000 4 100 4 1000 1000\n6 3 1 3 6 6\n201200\n2400 2400 True\n");
}

// A generic enumerator `En<T>` returned at TWO instantiations, `En<int>` by an
// `IEnumerable<int>` source and `En<string>` by an `IEnumerable<string>` one
// (§14.2: two types, two descriptors; each arm is built at its own bindings).
// Base printed `214 4 214|4940416 4 4940416|` and nothing for the string
// source (`EnA` driven through `En<int>`'s members).
BEZEL_TEST(generic_enumerator_class_candidate_set_9907, generic_enumerator_at_two_types_200x) {
    const std::string p =
        "module Conf;\n"
        "public class EnA: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  private _pad: string := \"pad\";\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i;\n"
        "end EnA;\n"
        "public class En<T>: IEnumerator<T>\n"
        "  private _i: int := 0;\n"
        "  private _v: T;\n"
        "  private _w: T;\n"
        "  public constructor(v: T, w: T) _v := v; _w := w; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 4;\n"
        "  end MoveNext;\n"
        "  public property Current: T => (if _i mod 2 = 0 then _v else _w);\n"
        "end En;\n"
        "public class SrcI: IEnumerable<int>\n"
        "  private _k: int;\n"
        "  public constructor(k: int) _k := k; end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<int>\n"
        "    if _k = 1 then return new En<int>(100, 7); end if;\n"
        "    return new EnA();\n"
        "  end GetEnumerator;\n"
        "end SrcI;\n"
        "public class SrcS: IEnumerable<string>\n"
        "  public constructor() end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<string>\n"
        "    return new En<string>(\"x\", \"y\");\n"
        "  end GetEnumerator;\n"
        "end SrcS;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var line := \"\";\n"
        "    for var r in 0..<200 do\n"
        "      line := \"\";\n"
        "      for var k in 1..2 do\n"
        "        var s := new SrcI(k);\n"
        "        var n := 0;\n"
        "        for var x in s do n := n + x; end for;\n"
        "        var d: IEnumerable<int> := new SrcI(k);\n"
        "        line := line + d.Sum().ToString() + \" \" + d.Count().ToString() + \" \" + n.ToString() + \"|\";\n"
        "      end for;\n"
        "      var t := new SrcS();\n"
        "      var acc := \"\";\n"
        "      for var x in t do acc := acc + x; end for;\n"
        "      var e: IEnumerable<string> := new SrcS();\n"
        "      for var x in e do acc := acc + x; end for;\n"
        "      line := line + acc + \" \" + e.Count().ToString();\n"
        "    end for;\n"
        "    Console.WriteLine(line);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "214 4 214|6 3 6|yxyxyxyx 4\n");
}

// A generic subclass `GEn<T>: AbsEn` returned through a private helper, so no
// return names the instantiation: both `GEn<string>` and `GEn<long>` are
// driven through the root `AbsEn` they are instances of. Base: exit 70 with
// no output; under ASan, a global-buffer-overflow.
BEZEL_TEST(generic_enumerator_class_candidate_set_9907, generic_subclass_through_helper_via_root_200x) {
    const std::string p =
        "module Conf;\n"
        "public abstract class AbsEn: IEnumerator<int>\n"
        "  protected _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 4;\n"
        "  end MoveNext;\n"
        "  public abstract readonly property Current: int;\n"
        "end AbsEn;\n"
        "public class GEn<T>: AbsEn\n"
        "  private _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public override property Current: int => _i * 100;\n"
        "end GEn;\n"
        "public class Src: IEnumerable<int>\n"
        "  private _k: int;\n"
        "  public constructor(k: int) _k := k; end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<int>\n"
        "    return Make();\n"
        "  end GetEnumerator;\n"
        "  private method Make(): owned IEnumerator<int>\n"
        "    if _k = 1 then return new GEn<string>(\"s\"); end if;\n"
        "    return new GEn<long>(5);\n"
        "  end Make;\n"
        "end Src;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var line := \"\";\n"
        "    for var r in 0..<200 do\n"
        "      line := \"\";\n"
        "      for var k in 1..2 do\n"
        "        var s := new Src(k);\n"
        "        var n := 0;\n"
        "        for var x in s do n := n + x; end for;\n"
        "        var d: IEnumerable<int> := new Src(k);\n"
        "        line := line + d.Sum().ToString() + \" \" + d.Count().ToString() + \" \" + n.ToString() + \"|\";\n"
        "      end for;\n"
        "    end for;\n"
        "    Console.WriteLine(line);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "1000 4 1000|1000 4 1000|\n");
}

// A `string` element at instantiation arms: `En<string>` (an `=> _v` getter,
// a borrow) and `EnB<int>` (a block getter minting a fresh +1), driven by the
// view's `for`-in and the Count / First / ToArray terminals (§29.1: the
// wrapper's `Current` is a borrow, so a minted +1 is held and released;
// under ASan, no leak and no use-after-free). Base: SIGSEGV (exit 139).
BEZEL_TEST(generic_enumerator_class_candidate_set_9907, string_element_instantiation_arms_terminals_200x) {
    const std::string p =
        "module Conf;\n"
        "public class EnA: IEnumerator<string>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: string => \"a\" + _i.ToString();\n"
        "end EnA;\n"
        "public class En<T>: IEnumerator<T>\n"
        "  private _i: int := 0;\n"
        "  private _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 2;\n"
        "  end MoveNext;\n"
        "  public property Current: T => _v;\n"
        "end En;\n"
        "public class EnB<T>: IEnumerator<string>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 2;\n"
        "  end MoveNext;\n"
        "  public property Current: string\n"
        "    get => do\n"
        "      return \"b\" + _i.ToString();\n"
        "    end;\n"
        "  end;\n"
        "end EnB;\n"
        "public abstract class AbsS: IEnumerator<string>\n"
        "  protected _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 2;\n"
        "  end MoveNext;\n"
        "  public abstract readonly property Current: string;\n"
        "end AbsS;\n"
        "public class ConcS: AbsS\n"
        "  public constructor() end constructor;\n"
        "  public override property Current: string => \"c\" + _i.ToString();\n"
        "end ConcS;\n"
        "public class Src: IEnumerable<string>\n"
        "  private _k: int;\n"
        "  public constructor(k: int) _k := k; end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<string>\n"
        "    if _k = 1 then return new En<string>(\"v\"); end if;\n"
        "    if _k = 2 then return new EnB<int>(); end if;\n"
        "    if _k = 3 then return Mk(); end if;\n"
        "    return new EnA();\n"
        "  end GetEnumerator;\n"
        "  private method Mk(): owned IEnumerator<string>\n"
        "    return new ConcS();\n"
        "  end Mk;\n"
        "end Src;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var line := \"\";\n"
        "    for var r in 0..<200 do\n"
        "      line := \"\";\n"
        "      for var k in 1..4 do\n"
        "        var d: IEnumerable<string> := new Src(k);\n"
        "        var acc := \"\";\n"
        "        for var x in d do acc := acc + x; end for;\n"
        "        line := line + acc + \" \" + d.Count().ToString() + \" \" + d.First() + \" \" + d.ToArray().Count.ToString() + \"|\";\n"
        "      end for;\n"
        "    end for;\n"
        "    Console.WriteLine(line);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "vv 2 v 2|b1b2 2 b1 2|c1c2 2 c1 2|a1a2a3 3 a1 3|\n");
}
