// Regression tests for issue #9903 -- an enumerator class whose `Current` is
// an AUTO-PROPERTY (`public property Current: int;`, assigned in `MoveNext`)
// was not driven through that property by the `IEnumerable<T>` view of a user
// source, nor by the `for`-in over the source's class-typed local.
//
// WHAT THE DOCUMENTS REQUIRE: stdlib §5 and spec §29.2 / §29.11 (v0.360): a
// terminal or `for`-in drives the `MoveNext` / `Current` of the object
// `GetEnumerator` returned. Spec §23.1 (v0.360): for an auto-property "the
// compiler generates the backing field, and every assignment to an
// auto-property stores into it", so its getter reads that field; the
// `private set` spelling ("read-write with private setter") is the same
// property.
//
// THE DEFECT: `enumeratorCurrentFn`, the wrapper's single-class `Current`
// resolution and the `for`-in's direct `Current` read resolved a block getter
// or an `=>` getter only. An auto-property has neither, so an open candidate
// set dropped to "a candidate this wrapper cannot call" and drove the object
// as `cands[0]` (an unrelated class), the single-class view returned the raw
// source (driven as an enumerator: a global-buffer-overflow), and the direct
// `for`-in left the loop variable unread. THE FIX: an auto-property `Current`
// is read through its generated backing-field getter. Every row below is RED
// on the base (r30-c1 @ 0a04ac3bb, re-proved @ 8f32cd0fb) and GREEN after; the base result is quoted
// on each row.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

// `EnA` (an unrelated enumerator, the class the base wrongly drove) and `EnB`,
// whose `Current` is an auto-property assigned in `MoveNext`.
const char* const kHeader =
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
    "public class EnB: IEnumerator<int>\n"
    "  private _i: int := 0;\n"
    "  public constructor() end constructor;\n"
    "  public method MoveNext(): bool\n"
    "    _i := _i + 1;\n"
    "    Current := _i * 10;\n"
    "    return _i <= 2;\n"
    "  end MoveNext;\n"
    "  public property Current: int;\n"
    "end EnB;\n";

// Sums the view and the class-typed local 200 times and prints the first
// round: `Sum Count view-for-in direct-for-in`.
const char* const kMain200 =
    "public class Program\n"
    "  public static method Main()\n"
    "    var line := \"\";\n"
    "    for var r in 0..<200 do\n"
    "      var d: IEnumerable<int> := new Src();\n"
    "      var n := 0;\n"
    "      for var x in d do n := n + x; end for;\n"
    "      var s := new Src();\n"
    "      var m := 0;\n"
    "      for var x in s do m := m + x; end for;\n"
    "      if r = 0 then\n"
    "        line := d.Sum().ToString() + \" \" + d.Count().ToString() + \" \" +\n"
    "                n.ToString() + \" \" + m.ToString();\n"
    "      end if;\n"
    "    end for;\n"
    "    Console.WriteLine(line);\n"
    "  end Main;\n"
    "end Program;\n";

void expectClean(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The issue's first repro: a `virtual` `GetEnumerator` (an OPEN candidate set,
// {EnA, EnB}) returning `EnB`. Base printed 6 3 (the view drove `EnB` as
// `EnA`).
BEZEL_TEST(auto_property_enumerator_current_9903, issue_repro_virtual_get_enumerator_open_set) {
    const std::string p = std::string(kHeader) +
        "public class Src: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new EnB();\n"
        "  end GetEnumerator;\n"
        "end Src;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var d: IEnumerable<int> := new Src();\n"
        "    Console.WriteLine(d.Sum());\n"
        "    Console.WriteLine(d.Count());\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "30\n2\n");
}

// The issue's second repro, the single-class path (a NON-virtual
// `GetEnumerator`), widened to both `for`-in spellings and run 200 times.
// Base: SIGSEGV (exit 139); under ASan, a global-buffer-overflow in `main`
// (the raw source driven as an enumerator).
BEZEL_TEST(auto_property_enumerator_current_9903, single_class_view_and_direct_for_in_200x) {
    const std::string p = std::string(kHeader) +
        "public class Src: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new EnB();\n"
        "  end GetEnumerator;\n"
        "end Src;\n" + kMain200;
    expectClean(p, "30 2 30 30\n");
}

// The `private set` spelling (§23.1 "read-write with private setter"), with a
// non-virtual `GetEnumerator` returning either class, so the two are told
// apart at run time. Base printed `6 3 6|6 3 6|` (the `EnB` round driven as
// `EnA`).
BEZEL_TEST(auto_property_enumerator_current_9903, private_set_auto_current_chosen_at_run_time_200x) {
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
        "public class EnB: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    Current := _i * 10;\n"
        "    return _i <= 2;\n"
        "  end MoveNext;\n"
        "  public property Current: int private set;\n"
        "end EnB;\n"
        "public class Src: IEnumerable<int>\n"
        "  private _k: int;\n"
        "  public constructor(k: int) _k := k; end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    if _k = 1 then return new EnB(); end if;\n"
        "    return new EnA();\n"
        "  end GetEnumerator;\n"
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
        "        line := line + d.Sum().ToString() + \" \" + d.Count().ToString() +\n"
        "                \" \" + n.ToString() + \"|\";\n"
        "      end for;\n"
        "    end for;\n"
        "    Console.WriteLine(line);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "30 2 30|6 3 6|\n");
}

// A `string` auto-property `Current` with a `private set`, read by the
// `for`-in over the view and over the class-typed local (a reference-counted
// element: under ASan, no leak and no use-after-free). Base: SIGSEGV; under
// ASan, a wild allocation size.
BEZEL_TEST(auto_property_enumerator_current_9903, string_private_set_auto_current_for_in_200x) {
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
        "public class EnS: IEnumerator<string>\n"
        "  private _i: int := 0;\n"
        "  public constructor() Current := \"\"; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    Current := \"s\" + (_i * 10).ToString();\n"
        "    return _i <= 2;\n"
        "  end MoveNext;\n"
        "  public property Current: string private set;\n"
        "end EnS;\n"
        "public class Src: IEnumerable<string>\n"
        "  public constructor() end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<string>\n"
        "    return new EnS();\n"
        "  end GetEnumerator;\n"
        "end Src;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var l := \"\";\n"
        "    for var r in 0..<200 do\n"
        "      var d: IEnumerable<string> := new Src();\n"
        "      var acc := \"\";\n"
        "      for var x in d do acc := acc + x + \",\"; end for;\n"
        "      var s := new Src();\n"
        "      for var x in s do acc := acc + x + \";\"; end for;\n"
        "      l := acc;\n"
        "    end for;\n"
        "    Console.WriteLine(l);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "s10,s20,s10;s20;\n");
}
