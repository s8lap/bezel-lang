// Regression tests for issue #9897 -- a GENERIC source class's virtual
// `GetEnumerator` is never dispatched: a non-generic subclass of an
// instantiation that OVERRIDES it was iterated with the BASE's enumerator.
//
// WHAT THE DOCUMENTS REQUIRE (spec §12.1, v0.361: a call to a `virtual`
// member runs the runtime class's `override`; stdlib §5, §29.11: a terminal
// or a `for`-in drives the enumerator `GetEnumerator` returns).
//
// THE DEFECT. The re-enumeration clone (wrapper slot 4, which every §5
// terminal and `for`-in calls) DID dispatch through the source object's
// vtable slot -- the #9868 fix -- so the override's body ran and handed out
// the override's enumerator class. The WRAPPER then drove that object
// through ONE enumerator class: the BASE's. `possibleEnumeratorClasses`
// (#9858) -- the function that computes the SET of classes the returned
// object can be -- returned an EMPTY set for a GENERIC source class (the
// enumerator's own bindings are erased there, so no arm can be built at the
// instantiation it was minted at), and the caller kept #9841's single-class
// resolution: the base's `EnA`. The override's `EnB` object was therefore
// driven as `EnA` (MEASURED: `6` -- EnA's 1+2+3 -- where `30` -- EnB's
// 10+20 -- is expected).
//
// THE FIX. `possibleEnumeratorClasses` excludes a generic source only while
// the enumerator's bindings are erased. A DISPATCHED `GetEnumerator`
// (virtual / override / abstract) runs a CONCRETE override's body, whose
// returned object is an ordinary instance, so the generic source gets the
// same "every qualifying class in scope" set a non-generic source gets (the
// #9858 machinery: the object's type descriptor is tested against each arm
// at run time, with the roots behind the arms).
//
// Every row below is RED on the base (r30-c1 @ 97eb5a003) and GREEN after;
// the base output is quoted on each row.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const bezel::test::JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const bezel::test::JitResult& r, int exitCode,
                   const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

void expectClean(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    didNotCrash(r, 0, out);
    assertNoLeak(r);
}

}  // namespace

// The issue's own repro (a generic source class `GSrc<T>`, a non-generic
// subclass `GDer: GSrc<int>` that OVERRIDES `GetEnumerator`, and a
// `GSrc<int>`-typed local holding a `GDer`). Spec §12.1: the call runs the
// runtime class's override, so every path must see the override's
// enumerator (`EnB`: 10, 20 -- sum 30). Base printed 6 6 6 30: the three
// paths through the `GSrc<int>`-typed local drove the BASE's enumerator
// (`EnA`: 1, 2, 3 -- sum 6) over the override's object, and only the
// `GDer`-typed receiver was right.
BEZEL_TEST(virtual_getenumerator_generic_override_9897, issue_repro_generic_base_override) {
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
        "public class GSrc<T>: IEnumerable<int>\n"
        "  private _tag: T;\n"
        "  public constructor(tag: T) _tag := tag; end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new EnA();\n"
        "  end GetEnumerator;\n"
        "end GSrc;\n"
        "public class GDer: GSrc<int>\n"
        "  public constructor(tag: int) base(tag); end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new EnB();\n"
        "  end GetEnumerator;\n"
        "end GDer;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var a: GSrc<int> := new GDer(1);\n"
        "    var n := 0;\n"
        "    for var x in a do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "    Console.WriteLine(a.Sum());\n"
        "    var d: IEnumerable<int> := a;\n"
        "    Console.WriteLine(d.Sum());\n"
        "    var g: GDer := new GDer(2);\n"
        "    Console.WriteLine(g.Sum());\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "30\n30\n30\n30\n");
}

// Every §5 terminal and the `for`-in over the GENERIC base-typed local, an
// `IEnumerable<int>` view of it, and a two-level override chain (a generic
// base -> a subclass -> a subclass of that), plus a base-typed FIELD holding
// the override. Base printed 6 6 6 3 1 6 30 (the base's enumerator: sum 6,
// count 3, first 1) where the override's enumerator gives sum 30, count 2,
// first 10.
BEZEL_TEST(virtual_getenumerator_generic_override_9897, every_terminal_and_two_level_chain) {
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
        "public class EnC: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  public constructor() end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 4;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i * 100;\n"
        "end EnC;\n"
        "public class GSrc<T>: IEnumerable<int>\n"
        "  private _tag: T;\n"
        "  public constructor(tag: T) _tag := tag; end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new EnA();\n"
        "  end GetEnumerator;\n"
        "end GSrc;\n"
        "public class GMid: GSrc<int>\n"
        "  public constructor(tag: int) base(tag); end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new EnB();\n"
        "  end GetEnumerator;\n"
        "end GMid;\n"
        "public class GLeaf: GMid\n"
        "  public constructor(tag: int) base(tag); end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new EnC();\n"
        "  end GetEnumerator;\n"
        "end GLeaf;\n"
        "public class Holder\n"
        "  private owned _src: GSrc<int>;\n"
        "  public constructor(s: owned GSrc<int>) _src := s; end constructor;\n"
        "  public method Total(): int\n"
        "    var d: IEnumerable<int> := _src;\n"
        "    return d.Sum();\n"
        "  end Total;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var a: GSrc<int> := new GLeaf(1);\n"
        "    var n := 0;\n"
        "    for var x in a do n := n + x; end for;\n"
        "    Console.WriteLine(n);\n"
        "    Console.WriteLine(a.Sum());\n"
        "    var d: IEnumerable<int> := a;\n"
        "    Console.WriteLine(d.Sum());\n"
        "    Console.WriteLine(d.Count());\n"
        "    var h := new Holder(new GLeaf(2));\n"
        "    Console.WriteLine(h.Total());\n"
        "    var g: GMid := new GLeaf(3);\n"
        "    Console.WriteLine(g.Sum());\n"
        "    var e: GSrc<int> := new GMid(4);\n"
        "    Console.WriteLine(e.Sum());\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "1000\n1000\n1000\n4\n1000\n1000\n30\n");
}

// Ownership, 200x: the override's enumerator owns a field, a `for`-in left by
// `break`, and a terminal -- every enumerator made is disposed exactly once
// (destructor counters). Base printed 3000 800 800 True: the base's
// enumerator (`EnA`) was driven everywhere (1+2+3 = 6 per terminal, 15 per
// iteration) where the override's enumerator gives 10+20 = 30 per terminal
// (62 per iteration). The counts (800 made, 800 freed -- four enumerators
// per iteration: the `IEnumerable<int>` view's eager fetch, `Sum`, `Count`
// and the `for`-in) are the same on both arms: the enumerators were always
// the override's OBJECTS, only driven as the base's class.
BEZEL_TEST(virtual_getenumerator_generic_override_9897, override_enumerator_disposed_exactly_once_200x) {
    const std::string p =
        "module Conf;\n"
        "public class Box\n"
        "  public constructor() end constructor;\n"
        "end Box;\n"
        "public class Counts\n"
        "  public static made: int := 0;\n"
        "  public static freed: int := 0;\n"
        "end Counts;\n"
        "public class EnA: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  private owned _box: Box;\n"
        "  public constructor() _box := new Box(); Counts.made := Counts.made + 1; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 3;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i;\n"
        "  destructor\n"
        "    Counts.freed := Counts.freed + 1;\n"
        "  end destructor;\n"
        "end EnA;\n"
        "public class EnB: IEnumerator<int>\n"
        "  private _i: int := 0;\n"
        "  private owned _box: Box;\n"
        "  public constructor() _box := new Box(); Counts.made := Counts.made + 1; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 2;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i * 10;\n"
        "  destructor\n"
        "    Counts.freed := Counts.freed + 1;\n"
        "  end destructor;\n"
        "end EnB;\n"
        "public class GSrc<T>: IEnumerable<int>\n"
        "  private _tag: T;\n"
        "  public constructor(tag: T) _tag := tag; end constructor;\n"
        "  public virtual method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new EnA();\n"
        "  end GetEnumerator;\n"
        "end GSrc;\n"
        "public class GDer: GSrc<int>\n"
        "  public constructor(tag: int) base(tag); end constructor;\n"
        "  public override method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new EnB();\n"
        "  end GetEnumerator;\n"
        "end GDer;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    for var k in 0..<200 do\n"
        "      var f: GSrc<int> := new GDer(1);\n"
        "      var d: IEnumerable<int> := f;\n"
        "      total := total + d.Sum() + d.Count();\n"
        "      for var x in d do\n"
        "        total := total + x;\n"
        "        if x = 20 then break; end;\n"
        "      end for;\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "    Console.WriteLine(Counts.made);\n"
        "    Console.WriteLine(Counts.freed);\n"
        "    Console.WriteLine(Counts.made = Counts.freed);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(p, "12400\n800\n800\nTrue\n");
}
