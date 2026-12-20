// Regression tests for issue #10862 -- a user class that implements
// `IEnumerable<T>` by DELEGATING its `GetEnumerator` to a built-in collection
// (`return _items.GetEnumerator();`) was handed to an `IEnumerable<T>`
// parameter or local as the RAW class instance, so the first interface call on
// it drove the class vtable as a §29.11 iterator vtable and the program
// crashed (a memory-safety defect).
//
// WHAT THE DOCUMENTS REQUIRE (spec §5.1, v0.363: "a type to an interface it
// implements or conforms to" is an implicit reference conversion; §29.11: a
// `for`-in or an explicit `GetEnumerator()` over the `IEnumerable<T>` value
// drives the `MoveNext` / `Current` of the enumerator the source's own
// `GetEnumerator` returns; §29.2: the view is disposed exactly once).
//
// THE DEFECT: `wrapUserClassAsIEnumerable` (LlvmBackend_Assign.cpp) builds
// the §29.2 view either from an enumerator CLASS it finds structurally, or --
// for a `yield` body -- from the `$ad` family that re-dispatches through the
// returned value's own iterator vtable. A delegating body with NO enumerator
// class anywhere in the program matched neither, so the wrapper DECLINED and
// returned the raw class: MEASURED on the base, exit 139 at
// `p.GetEnumerator()` inside the callee (ASan: a wild jump into
// `td$...Animal` / a global-buffer-overflow before `itmap$...Q`), and a SEGV
// at the local's scope-end Dispose on the store path. THE FIX: such a source
// takes the `$ad`-only wrapper the yield generator takes; the existing
// per-instance §29.11 slot-0 self-reference test still decides at run time.
// Because the view is now a wrapper, §8.5's dynamic `ToString` over it reads
// the wrapped SOURCE (row 5), as it must for any §29.2 view.
//
// Every row is RED on the base (r30-c1 @ ce27722d8 plus the #10830 commit,
// fix reverted: each program SEGVs, exit 139) and GREEN after.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;
using bezel::test::runAotModulesChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The sanitizer leg really ran, the program exited normally with the expected
// output, and AddressSanitizer did not fire.
void ranWithAnswer(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// ... and LeakSanitizer counted nothing.
void ranCleanWithAnswer(const JitResult& r, const std::string& out) {
    ranWithAnswer(r, out);
    const std::string text = diagnosticText(r);
    unsigned long long bytes = 0, allocs = 0;
    BEZEL_EXPECT_FALSE(
        bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs));
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// Row 1 (§5.1, §29.11): the ISSUE'S OWN REPRO -- a single candidate, no
// overload involved; the callee calls `GetEnumerator()` on its
// `IEnumerable<Animal>` parameter. Base: SEGV (exit 139).
//
// LeakSanitizer is off for this row (`runAotCheckedLenient`; ASan stays on):
// the repro's `GetEnumerator` body returns the enumerator of a TEMPORARY
// `new Array<Animal>(0)`, and that body leaks its arrays on its own --
// MEASURED on a direct `v.GetEnumerator()` with no conversion at all (2
// objects per call) -- which is a separate defect from this one. Row 2 is the
// leak-checked twin over an owned field.
BEZEL_TEST(user_ienumerable_delegating_enumerator_10862,
           issue_repro_interface_call_on_parameter_runs_spec_29_11) {
    const std::string src =
        "module MS10;\n"
        "public class Animal\n"
        "  public Name: string;\n"
        "  public constructor(n: string) Name := n; end constructor;\n"
        "end Animal;\n"
        "public class Box: IEnumerable<Animal>\n"
        "  public constructor() end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<Animal>\n"
        "    return new Array<Animal>(0).GetEnumerator();\n"
        "  end GetEnumerator;\n"
        "end Box;\n"
        "public static class Q\n"
        "  public static method F(xs: Animal, p: IEnumerable<Animal>): int\n"
        "    if p = null then return 0; end if;\n"
        "    using var e := p.GetEnumerator();\n"
        "    if e = null then return 0; end if;\n"
        "    return 1;\n"
        "  end F;\n"
        "end Q;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var xs: Animal := new Animal(\"a\");\n"
        "    var v: Box := new Box();\n"
        "    Console.WriteLine(Q.F(xs, v));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    ranWithAnswer(runAotCheckedLenient(src), "1\n");
}

// Row 2 (§29.2, §29.11, §28.2): the delegating source over an OWNED
// `OwningArray<Animal>` field, drained at a parameter (twice, then through an
// explicit enumerator), passed as a TEMPORARY (the wrapper owns it), at an
// `IEnumerable<string>` parameter, and bound to an `IEnumerable<Animal>` local
// (the store path) -- 200 times, under LeakSanitizer. Base: SEGV (exit 139).
BEZEL_TEST(user_ienumerable_delegating_enumerator_10862,
           delegating_source_at_parameter_and_local_values_no_leak_spec_29_2) {
    const std::string src =
        "module Conf;\n"
        "public class Animal\n"
        "  public Name: string;\n"
        "  public constructor(n: string) Name := n; end constructor;\n"
        "end Animal;\n"
        "public class Box: IEnumerable<Animal>\n"
        "  private owned Items: OwningArray<Animal>;\n"
        "  public constructor()\n"
        "    Items := new OwningArray<Animal>();\n"
        "    Items.Add(new Animal(\"ab\"));\n"
        "    Items.Add(new Animal(\"cde\"));\n"
        "  end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<Animal>\n"
        "    return Items.GetEnumerator();\n"
        "  end GetEnumerator;\n"
        "end Box;\n"
        "public static class Q\n"
        "  public static method F(p: IEnumerable<Animal>): int\n"
        "    var n := 0;\n"
        "    for var a in p do n := n + a.Name.Length; end for;\n"
        "    for var a in p do n := n + 10; end for;\n"
        "    using var e := p.GetEnumerator();\n"
        "    while e.MoveNext() do n := n + 100 * e.Current.Name.Length; end while;\n"
        "    return n;\n"
        "  end F;\n"
        "  public static method S(p: IEnumerable<string>): string\n"
        "    var s := \"\";\n"
        "    for var x in p do s := s + x; end for;\n"
        "    return s;\n"
        "  end S;\n"
        "end Q;\n"
        "public class SBox: IEnumerable<string>\n"
        "  private owned Items: Array<string>;\n"
        "  public constructor()\n"
        "    Items := new Array<string>();\n"
        "    Items.Add(\"x\"); Items.Add(\"yz\");\n"
        "  end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<string>\n"
        "    return Items.GetEnumerator();\n"
        "  end GetEnumerator;\n"
        "end SBox;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var v: Box := new Box();\n"
        "      total := Q.F(v);\n"
        "      total := total + Q.F(new Box());\n"
        "      var sb := new SBox();\n"
        "      if Q.S(sb) <> \"xyz\" then return 1; end if;\n"
        "      var a: IEnumerable<Animal> := v;\n"
        "      for var x in a do total := total + 1; end for;\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    ranCleanWithAnswer(runAotChecked(src), "1052\n");
}

// Row 3 (§22.6, §5.1, §29.11): the call the DECIDABLE overload grid admits
// since #10830 (`F(xs: Animal, p: IEnumerable<Animal>)` beside
// `F<T>(xs: T, p: IEnumerable<Animal>)`), with a callee that USES the
// parameter. §22.6 picks the non-generic candidate; the sum of the name
// lengths is 5, 200 times. Base (with #10830, without this fix): SEGV.
BEZEL_TEST(user_ienumerable_delegating_enumerator_10862,
           overload_grid_admitted_call_iterates_parameter_spec_22_6) {
    const std::string src =
        "module Conf;\n"
        "public class Animal\n"
        "  public Name: string;\n"
        "  public constructor(n: string) Name := n; end constructor;\n"
        "end Animal;\n"
        "public class Box: IEnumerable<Animal>\n"
        "  private owned Items: OwningArray<Animal>;\n"
        "  public constructor()\n"
        "    Items := new OwningArray<Animal>();\n"
        "    Items.Add(new Animal(\"ab\"));\n"
        "    Items.Add(new Animal(\"cde\"));\n"
        "  end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<Animal>\n"
        "    return Items.GetEnumerator();\n"
        "  end GetEnumerator;\n"
        "end Box;\n"
        "public static class Q\n"
        "  public static method F(xs: Animal, p: IEnumerable<Animal>): int\n"
        "    var n := 0;\n"
        "    for var a in p do n := n + a.Name.Length; end for;\n"
        "    return n;\n"
        "  end F;\n"
        "  public static method F<T>(xs: T, p: IEnumerable<Animal>): int\n"
        "    return 2;\n"
        "  end F;\n"
        "end Q;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var xs: Animal := new Animal(\"a\");\n"
        "      var v: Box := new Box();\n"
        "      total := total + Q.F(xs, v);\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    ranCleanWithAnswer(runAotChecked(src), "1000\n");
}

// Row 4 (§2.5, §29.11): the source class IMPORTED from another module.
// Base: SEGV.
BEZEL_TEST(user_ienumerable_delegating_enumerator_10862,
           imported_delegating_source_at_parameter_spec_2_5) {
    const std::string lib =
        "module LibD;\n"
        "public class Animal\n"
        "  public Name: string;\n"
        "  public constructor(n: string) Name := n; end constructor;\n"
        "end Animal;\n"
        "public class Box: IEnumerable<Animal>\n"
        "  private owned Items: OwningArray<Animal>;\n"
        "  public constructor()\n"
        "    Items := new OwningArray<Animal>();\n"
        "    Items.Add(new Animal(\"ab\"));\n"
        "    Items.Add(new Animal(\"cde\"));\n"
        "  end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<Animal>\n"
        "    return Items.GetEnumerator();\n"
        "  end GetEnumerator;\n"
        "end Box;\n";
    const std::string app =
        "module AppD;\n"
        "import LibD;\n"
        "public static class Q\n"
        "  public static method F(p: IEnumerable<Animal>): int\n"
        "    var n := 0;\n"
        "    for var a in p do n := n + a.Name.Length; end for;\n"
        "    return n;\n"
        "  end F;\n"
        "end Q;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      using var v: Box := new Box();\n"
        "      total := total + Q.F(v);\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    ranCleanWithAnswer(
        runAotModulesChecked({ModuleSource{"LibD", lib}, ModuleSource{"AppD", app}},
                             "AppD"),
        "1000\n");
}

// Row 5 (§8.5, §5.1, §29.2): §8.5's dynamic `ToString` over the
// `IEnumerable<int>` view answers the SOURCE's (`M.A`): the reference
// conversion keeps the object's identity, though the view is held as its §29.2
// wrapper. Here the source has an enumerator CLASS (the wrapper family that
// already existed); the delegating twin is
// generic_interface_type_arg_conversion_4892's `record_iequatable_self_and_
// user_ienumerable_accepted_and_run`, which this fix's wrapper would otherwise
// have turned into the same crash. Base: SEGV (the wrapper's slot 3 is
// `Current`, and its vtable reads as "a string" to `bz_obj_is_string`).
BEZEL_TEST(user_ienumerable_delegating_enumerator_10862,
           interpolated_ienumerable_view_renders_source_spec_8_5) {
    const std::string src =
        "module M;\n"
        "public class En: IEnumerator<int>\n"
        "  private _i: int;\n"
        "  public constructor() _i := 0; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 2;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i;\n"
        "end En;\n"
        "public class A: IEnumerable<int>\n"
        "  public constructor() end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<int>\n"
        "    return new En();\n"
        "  end GetEnumerator;\n"
        "end A;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var a := new A();\n"
        "    var en: IEnumerable<int> := a;\n"
        "    var n := 0;\n"
        "    for var x in en do n := n + x; end for;\n"
        "    Console.WriteLine($\"{en} {n}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    ranCleanWithAnswer(runAotChecked(src), "M.A 3\n");
}
