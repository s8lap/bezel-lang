// Regression tests for issue #9898 -- the `IEnumerable<T>` view of a user
// source whose `GetEnumerator` dispatches (`virtual` or `abstract`, so #9858's
// candidate set is OPEN) and returns a subclass of an ABSTRACT enumerator
// class drove the object as ANOTHER, unrelated enumerator class: an ASan
// heap-buffer-overflow (a memory-safety defect).
//
// WHAT THE DOCUMENTS REQUIRE (stdlib §5 and spec §29.11, v0.360: a terminal or
// `for`-in drives the `MoveNext` / `Current` of the object `GetEnumerator`
// returned; spec §12.5: an `abstract` class has no instances, and its
// concrete subclass implements every abstract member).
//
// THE DEFECT: `possibleEnumeratorClasses` admitted the abstract `AbsEn`
// (inherited `MoveNext`, an `abstract property Current` with a declared type)
// as a candidate. Its `Current` has no getter, so the wrapper's "a candidate
// this wrapper cannot call" fallback dropped the whole set and drove the
// object as `cands[0]`, the unrelated `EnA`. THE FIX: an `abstract` or
// `closed` class is never a candidate (it cannot be the dynamic type); its
// concrete subclasses are, each with its own descriptor. Every row below is
// RED on the base (r30-c1 @ 8c5d9d0b9) and GREEN after; the base result is
// quoted on each row.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

// `EnA` (an unrelated enumerator, the class the base wrongly drove), the
// abstract `AbsEn`, and its two concrete subclasses. `Counts` tallies every
// enumerator made and freed.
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
    "end AbsEn;\n"
    "public class ConcEn: AbsEn\n"
    "  public constructor() end constructor;\n"
    "  public override property Current: int => _i * 100;\n"
    "end ConcEn;\n"
    "public class ConcEn2: AbsEn\n"
    "  public constructor() end constructor;\n"
    "  public override property Current: int => _i * 7;\n"
    "end ConcEn2;\n";

void expectClean(const std::string& body, const std::string& out) {
    auto r = runAotChecked(std::string(kHeader) + body);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The issue's repro, widened to every §5 terminal and both `for`-in spellings.
// `Src.GetEnumerator` is `virtual` (an OPEN candidate set) and returns a
// `ConcEn`, a subclass of the abstract `AbsEn` (inherited `MoveNext`,
// `abstract property Current`). Base printed 6 3 1 3 6 1000 (the view drove
// the 16-byte `ConcEn` as the unrelated `EnA`; only the direct `for`-in over
// the class-typed local was right); under ASan, a heap-buffer-overflow in
// `EnA$DisposeCore`.
BEZEL_TEST(abstract_enumerator_class_candidate_set_9898, issue_repro_virtual_get_enumerator_every_terminal) {
    const std::string p =
        "public class Src: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new ConcEn();\n"
        "  end GetEnumerator;\n"
        "end Src;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var d: IEnumerable<int> := new Src();\n"
        "    Console.WriteLine(d.Sum());\n"
        "    Console.WriteLine(d.Count());\n"
        "    Console.WriteLine(d.First());\n"
        "    Console.WriteLine(d.ToArray().Count);\n"
        "    var n := 0;\n"
        "    for var x in d do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "    var s: Src := new Src();\n"
        "    n := 0;\n"
        "    for var x in s do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "1000\n4\n100\n4\n1000\n1000\n");
}

// An `abstract` source `GetEnumerator` (#9868's shape): `S1` returns the
// abstract-enumerator subclass `ConcEn`, `S2` the plain `EnA`. The `for`-in
// over the base-typed local, every terminal over the `IEnumerable<int>` view,
// and a `for`-in through an `IEnumerable<int>` parameter. Base printed
// 1000 6 3 1 3 6 6 6 (only the direct `for`-in right); under ASan, a
// heap-buffer-overflow in `EnA$DisposeCore`.
BEZEL_TEST(abstract_enumerator_class_candidate_set_9898, abstract_get_enumerator_for_in_and_terminals) {
    const std::string p =
        "public abstract class ASrc: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public abstract method GetEnumerator(): owned IEnumerator<int>;\n"
        "end ASrc;\n"
        "public class S1: ASrc\n"
        "  public constructor() end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new ConcEn();\n"
        "  end GetEnumerator;\n"
        "end S1;\n"
        "public class S2: ASrc\n"
        "  public constructor() end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new EnA();\n"
        "  end GetEnumerator;\n"
        "end S2;\n"
        "public class Program\n"
        "  private static method Total(e: IEnumerable<int>): int\n"
        "    var n := 0;\n"
        "    for var x in e do n := n + x; end for;\n"
        "    return n;\n"
        "  end Total;\n"
        "  public static method Main()\n"
        "    var a: ASrc := new S1();\n"
        "    var b: ASrc := new S2();\n"
        "    var n := 0;\n"
        "    for var x in a do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "    var d: IEnumerable<int> := a;\n"
        "    Console.WriteLine(d.Sum());\n"
        "    Console.WriteLine(d.Count());\n"
        "    Console.WriteLine(d.First());\n"
        "    Console.WriteLine(d.ToArray().Count);\n"
        "    Console.WriteLine(Total(d));\n"
        "    var e: IEnumerable<int> := b;\n"
        "    Console.WriteLine(e.Sum());\n"
        "    Console.WriteLine(Total(e));\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "1000\n1000\n4\n100\n4\n1000\n6\n6\n");
}

// Two concrete subclasses of the abstract enumerator (`ConcEn`, `ConcEn2`) and
// an unrelated `EnA`, chosen at RUN time by one `virtual` `GetEnumerator`:
// each object must be driven as the class it is (a descriptor switch over
// the concrete candidates). Base printed 6 6 3 three times (every object
// driven as `EnA`); under ASan, a heap-buffer-overflow on the first object.
BEZEL_TEST(abstract_enumerator_class_candidate_set_9898, two_concrete_subclasses_chosen_at_run_time) {
    const std::string p =
        "public class Src: IEnumerable<int>\n"
        "  private _k: int;\n"
        "  public constructor(k: int) _k := k; end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<int>\n"
        "    if _k = 1 then\n"
        "      return new ConcEn();\n"
        "    end if;\n"
        "    if _k = 2 then\n"
        "      return new ConcEn2();\n"
        "    end if;\n"
        "    return new EnA();\n"
        "  end GetEnumerator;\n"
        "end Src;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    for var k in 1..3 do\n"
        "      var d: IEnumerable<int> := new Src(k);\n"
        "      var n := 0;\n"
        "      for var x in d do n := n + x; end for;\n"
        "      Console.WriteLine(d.Sum() + 0 * n);\n"
        "      Console.WriteLine(n);\n"
        "      Console.WriteLine(d.Count());\n"
        "    end for;\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "1000\n1000\n4\n70\n70\n4\n6\n6\n3\n");
}

// The abstract enumerator two levels deep: `AbsEn` (abstract, `MoveNext`) ->
// `AbsMid` (abstract, adds a helper) -> `Leaf` (implements `Current`), from an
// `abstract` `GetEnumerator`. Neither abstract class can be the dynamic type;
// `Leaf` inherits `MoveNext` across both. Base printed 30 6 3 6; under ASan,
// a heap-buffer-overflow in `EnA$DisposeCore`.
BEZEL_TEST(abstract_enumerator_class_candidate_set_9898, abstract_enumerator_two_levels_deep) {
    const std::string p =
        "public abstract class AbsMid: AbsEn\n"
        "  public constructor() end constructor;\n"
        "  public method Scale(): int => 3;\n"
        "end AbsMid;\n"
        "public class Leaf: AbsMid\n"
        "  public constructor() end constructor;\n"
        "  public override property Current: int => _i * Scale();\n"
        "end Leaf;\n"
        "public abstract class ASrc: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public abstract method GetEnumerator(): owned IEnumerator<int>;\n"
        "end ASrc;\n"
        "public class S1: ASrc\n"
        "  public constructor() end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new Leaf();\n"
        "  end GetEnumerator;\n"
        "end S1;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var a: ASrc := new S1();\n"
        "    var n := 0;\n"
        "    for var x in a do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "    var d: IEnumerable<int> := a;\n"
        "    Console.WriteLine(d.Sum());\n"
        "    Console.WriteLine(d.Count());\n"
        "    n := 0;\n"
        "    for var x in d do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "30\n30\n4\n30\n");
}

// 200 iterations: a `for`-in over the view that `break`s after two elements,
// two terminals, and a direct `for`-in over the class-typed local that
// `break`s after three. Every enumerator (`AbsEn`'s constructor counts it,
// its destructor counts it freed) is disposed exactly once. Base printed
// 123000 True (the view's elements were `EnA`'s); under ASan, a
// heap-buffer-overflow in `EnA$DisposeCore` on the first iteration.
BEZEL_TEST(abstract_enumerator_class_candidate_set_9898, loop_200x_with_break_disposes_each_enumerator_once) {
    const std::string p =
        "public class Src: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new ConcEn();\n"
        "  end GetEnumerator;\n"
        "end Src;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var tot := 0;\n"
        "    for var k in 0..<200 do\n"
        "      var d: IEnumerable<int> := new Src();\n"
        "      for var x in d do\n"
        "        tot := tot + x;\n"
        "        if x >= 200 then break; end if;\n"
        "      end for;\n"
        "      tot := tot + d.Sum() + d.Count();\n"
        "      var s: Src := new Src();\n"
        "      for var x in s do\n"
        "        tot := tot + x;\n"
        "        if x >= 300 then break; end if;\n"
        "      end for;\n"
        "    end for;\n"
        "    Console.WriteLine(tot);\n"
        "    Console.WriteLine(Counts.made = Counts.freed);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "380800\nTrue\n");
}
