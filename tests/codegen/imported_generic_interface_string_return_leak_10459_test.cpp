// fix #10459 — one read-face rule for a `string` result, judged under the
// substitution of the declaration that produces it.
//
// SPEC (v0.361).
//   * §28.3 *Bare-type-parameter returns*, clause 1: the rule is keyed on
//     the "declared return type — read from the signature *before* generic
//     substitution", and applies "at every call site, instantiation and
//     callee kind"; clause 2: it is "inherited by implementations and
//     overrides ... at every call site, direct or dispatched".
//   * the same passage, caller-side clause 3: "At a value or
//     runtime-managed instantiation the result is not a borrow"; callee-side
//     clause 1: at such a substitution "returning a parameter copies the
//     value". At `T = string` a member declared `T` therefore hands its
//     caller a `string` of its own, exactly as a member declared `string`.
//   * §14.1: classes, interfaces, records and methods may be generic; §26.4:
//     so may an extension block, whose head binds the block's parameters.
//   * §23.3: "Each accessor uses `=> expression` or `=> do ... end`" — two
//     spellings of one getter; §23.4: an indexer is a property whose name is
//     replaced by a parameter list.
//   * §28.9: `string` is runtime-managed, "the type's lifetime is managed by
//     the runtime without user involvement" — no read of a member may leak
//     the string or release it twice.
//   * §7.5: "`x?.M` returns null if `x` is null; otherwise it performs the
//     access."
//   * §6.6 / §17.6: `a[i] OP= v` is `a[i] := a[i] OP v`, "The indexer's
//     getter and setter are each called once."; §6.6 again: "`x ??= e`
//     assigns `e` only when `x`'s current value is null" (§7.7).
//   * §14.2: `where T: IFoo` accepts "Non-nullable types conforming to
//     `IFoo`", so a member read through `T` is the interface's member at
//     the bound's type arguments.
//
// THE DEFECT. Whether a `string` result crossing a member boundary carries a
// reference was decided twice — once where the member's body is emitted and
// once where it is read — by tests that looked at the member's SHAPE and at
// whatever generic substitution happened to be active. Every disagreement is
// a leak (the reader retains on top of a +1) or an over-release (the reader
// releases a borrow). The issue's repro is one such pair: an imported
// `IGet<string>.Get` declared `T` was read as a borrow while its implementer
// had minted the copy.
//
// THE RULE. A read face (method call, property read, indexer read) whose
// result is a `string` under the substitution of its DECLARATION hands back
// exactly +1 at every function boundary — a method body, a standalone block
// getter, a vtable / itable slot, an exported accessor stub — and an inlined
// expression-bodied accessor yields its body's own value, classified by the
// same predicate under the receiver's instantiation. The reader asks the same
// question of the read's own type. No member-shape list is consulted.
//
// ORACLE. `runAotChecked` / `runAotModulesChecked`: the strict AOT path with
// the checked runtime, so an over-release aborts and a leak is counted by
// LeakSanitizer. Every row loops 200 times; a row's "RED on the base" figure
// was MEASURED on r30-c1 @ 57bd9c7d3 with the same program under
// `--sanitize=address`.
//
// ROWS. Every row is RED on the base except the two named controls at the
// end, which are green on the base and RED under the wrong fix each one
// names (both wrong fixes are the refuted fix-forward 3, 6db05d2d5).
//
// The eight rows before the controls belong to the fix-forward of fc057fa67
// (refuted by rev-m45-ff4): their figures were MEASURED on r30-c1 @
// a117ab5d8 and on fc057fa67 with the same program under
// `--sanitize=address`. The first three are RED on fc057fa67 for the
// regression it introduced and RED on the base for a lambda read in the
// same class / extension, which fc057fa67 had fixed. The last two pin the
// instantiation an inlined getter's body runs under when its receiver is
// TYPED (#10669): RED on the base and on fc057fa67.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program compiled, linked and ran to completion with the exact output,
// and neither AddressSanitizer nor the §28.9 over-release check fired.
void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes (LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0).
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ---------------------------------------------------------------------------
// The issue's literal repro: `IGet<string>.Get`, declared to return the
// interface's own type parameter `T`, called on an IMPORTED implementer.
// RED on the base: leaked 7000 B in 400 allocations (the importer retained on
// top of the copy the implementer's `return` minted).
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           issue_10459_literal_repro_spec_28_3_clause_2) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib",
                    "module Lib;\n"
                    "public interface IGet<T>\n"
                    "  method Get(x: T): T;\n"
                    "end IGet;\n"
                    "public class CS: IGet<string>\n"
                    "  public constructor() end constructor;\n"
                    "  public method Get(x: string): string\n"
                    "    return x + \"!\";\n"
                    "  end Get;\n"
                    "end CS;\n"});
    mods.push_back({"App",
                    "module App;\n"
                    "import Lib;\n"
                    "public class Prog\n"
                    "  static method D3(e: IGet<string>): string\n"
                    "    return e.Get(\"y\");\n"
                    "  end D3;\n"
                    "  public static method Main(): int\n"
                    "    var t := 0;\n"
                    "    for var i in 0..<200 do\n"
                    "      var s := \"w\" + i.ToString();\n"
                    "      using var c := new CS();\n"
                    "      var r := D3(c);\n"
                    "      t := t + r.Length;\n"
                    "    end for;\n"
                    "    Console.WriteLine(t);\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Prog;\n"});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranWith(r, "400\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// The same member reached through a type-parameter bound
// (`where E: IGet<string>`). RED on the base: leaked 7000 B in 400 allocations.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           issue_10459_bound_call_twin_spec_28_3_clause_2) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib",
                    "module Lib;\n"
                    "public interface IGet<T>\n"
                    "  method Get(x: T): T;\n"
                    "end IGet;\n"
                    "public class CS: IGet<string>\n"
                    "  public constructor() end constructor;\n"
                    "  public method Get(x: string): string\n"
                    "    return x + \"!\";\n"
                    "  end Get;\n"
                    "end CS;\n"});
    mods.push_back({"App",
                    "module App;\n"
                    "import Lib;\n"
                    "public class Prog\n"
                    "  static method D3<E>(e: E): string where E: IGet<string>\n"
                    "    return e.Get(\"y\");\n"
                    "  end D3;\n"
                    "  public static method Main(): int\n"
                    "    var t := 0;\n"
                    "    for var i in 0..<200 do\n"
                    "      var s := \"w\" + i.ToString();\n"
                    "      using var c := new CS();\n"
                    "      var r := D3(c);\n"
                    "      t := t + r.Length;\n"
                    "    end for;\n"
                    "    Console.WriteLine(t);\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Prog;\n"});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranWith(r, "400\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// An IMPORTED generic class's block getter declared `T`, read at `B<string>`.
// The getter is lowered in the importer as a standalone function, a +1 at
// every exit. RED on the base: aborted with "refcount over-release (string)" — the getter was not judged a `string`
// getter (its declared type is `T`), returned its field as a borrow, and the
// reader released it.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           imported_t_block_getter_read_spec_23_3_28_3) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib",
                    "module Lib;\n"
                    "public class B<T>\n"
                    "  protected _v: T;\n"
                    "  protected _k: int := 1;\n"
                    "  public constructor(v: T) _v := v; end constructor;\n"
                    "  public method Own(): T\n"
                    "    return _v;\n"
                    "  end Own;\n"
                    "  public property PD: T\n"
                    "    get => do\n"
                    "      return _v;\n"
                    "    end;\n"
                    "  end PD;\n"
                    "end B;\n"});
    mods.push_back({"App",
                    "module App;\n"
                    "import Lib;\n"
                    "public class Prog\n"
                    "  public static method Main(): int\n"
                    "    var t := 0;\n"
                    "    for var i in 0..<200 do\n"
                    "      var s := \"w\" + i.ToString();\n"
                    "      using var b := new B<string>(s);\n"
                    "      var r := b.PD;\n"
                    "      t := t + r.Length;\n"
                    "    end for;\n"
                    "    Console.WriteLine(t);\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Prog;\n"});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// The single-module twin: a block getter declared `T` over `B<string>`.
// RED on the base: aborted with "refcount over-release (string)".
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           t_block_getter_read_spec_23_3_28_3) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Own(): T\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public property PD: T\n"
        "    get => do\n"
        "      return _v;\n"
        "    end;\n"
        "  end PD;\n"
        "end B;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var b := new B<string>(s);\n"
        "      var r := b.PD;\n"
        "      t := t + r.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// A `T`-typed property read through an interface (`IHas<string>.P`): the itable
// slot must hold +1, as it does for a getter declared `string`. RED on the
// base: aborted with "refcount over-release (string)" — the slot-fill normalization read the DECLARED type and left
// the `T` getter's borrow in the slot, while the dynamic read released it.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           t_property_through_interface_slot_spec_23_2_28_3) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public interface IHas<T>\n"
        "  readonly property P: T;\n"
        "end IHas;\n"
        "public class B<T>: IHas<T>\n"
        "  protected _v: T;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Own(): T\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public property P: T => _v;\n"
        "end B;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var d := new B<string>(s);\n"
        "      var g: IHas<string> := d;\n"
        "      var r := g.P;\n"
        "      t := t + r.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// A `T`-typed `virtual` property whose override has two exits, one a +1
// (`return this.Own();`) and one a borrow (`return _v;`). Every exit of a slot
// getter hands back +1. RED on the base: aborted with "refcount over-release (string)" on the borrow exit.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           t_virtual_multi_exit_getter_spec_23_3_28_3) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Own(): T\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public virtual property P: T => _v;\n"
        "end B;\n"
        "public class K<T>: B<T>\n"
        "  public constructor(v: T) base(v); end constructor;\n"
        "  public override property P: T\n"
        "    get => do\n"
        "      if _k > 5 then\n"
        "        return this.Own();\n"
        "      end if;\n"
        "      return _v;\n"
        "    end;\n"
        "  end P;\n"
        "end K;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var d := new K<string>(s);\n"
        "      var b: B<string> := d;\n"
        "      var r := b.P;\n"
        "      t := t + r.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// The declared-`string` twin with +1 on EVERY exit. RED on the base: leaked 7290 B in 400 allocations over the 200 iterations
// — a block body that is not exactly one `return` was wrapped in the retaining
// slot thunk whatever its exits yield (the defect #6449's note records).
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           string_virtual_multi_statement_producer_getter_spec_23_3_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B\n"
        "  protected _v: string;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method Own(): string\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public virtual property P: string => _v;\n"
        "end B;\n"
        "public class K: B\n"
        "  public constructor(v: string) base(v); end constructor;\n"
        "  public override property P: string\n"
        "    get => do\n"
        "      if _k > 5 then\n"
        "        return this.Own();\n"
        "      end if;\n"
        "      return this.Own();\n"
        "    end;\n"
        "  end P;\n"
        "end K;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var d := new K(s);\n"
        "      var b: B := d;\n"
        "      var r := b.P;\n"
        "      t := t + r.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// `b?.P` on a `virtual` `string` property: the same slot, the same +1 as `b.P`
// (§7.5: "otherwise it performs the access"). RED on the base: leaked 7290 B in 400 allocations over the 200 iterations — the `?.` spelling was classified a borrow.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           string_virtual_null_conditional_read_spec_7_5_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B\n"
        "  protected _v: string;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method Own(): string\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public virtual property P: string => _v;\n"
        "end B;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var b := new B(s);\n"
        "      var r := b?.P;\n"
        "      t := t + 2;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "400\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// A bare `P` inside the class (`this.P`) on a `virtual` `string` property: the
// same slot again. RED on the base: leaked 7290 B in 400 allocations over the 200 iterations.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           string_virtual_bare_identifier_read_spec_23_2_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B\n"
        "  protected _v: string;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method Own(): string\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public virtual property P: string => _v;\n"
        "  public method Rd(): int\n"
        "    var r := P;\n"
        "    return r.Length;\n"
        "  end Rd;\n"
        "end B;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var b := new B(s);\n"
        "      t := t + b.Rd();\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// A bare `P` on a non-virtual BLOCK getter: a call of the standalone getter,
// +1 at every exit (#6449). RED on the base: leaked 7290 B in 400 allocations over the 200 iterations — the bare spelling
// classified the block by its returned expression.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           string_block_getter_bare_identifier_read_spec_23_3_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B\n"
        "  protected _v: string;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method Own(): string\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public property P: string\n"
        "    get => do\n"
        "      return _v;\n"
        "    end;\n"
        "  end P;\n"
        "  public method Rd(): int\n"
        "    var r := P;\n"
        "    return r.Length;\n"
        "  end Rd;\n"
        "end B;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var b := new B(s);\n"
        "      t := t + b.Rd();\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// `b[1]` over `get => this.Own();`: the inlined body's +1 is the reader's.
// RED on the base: leaked 7290 B in 400 allocations over the 200 iterations — an indexer read was never classified +1.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           string_indexer_producer_read_spec_23_4_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B\n"
        "  protected _v: string;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method Own(): string\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public property [i: int]: string\n"
        "    get => this.Own();\n"
        "    set => do _v := value; end;\n"
        "  end;\n"
        "end B;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var b := new B(s);\n"
        "      var r := b[1];\n"
        "      t := t + r.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// A block indexer getter with a +1 exit and a borrow exit, both taken. The
// standalone getter hands back +1 at every exit and the read transfers it.
// RED on the base: leaked 7290 B in 400 allocations over the 200 iterations.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           string_indexer_multi_exit_block_spec_23_4_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B\n"
        "  protected _v: string;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method Own(): string\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public property [i: int]: string\n"
        "    get => do\n"
        "      if i > 5 then\n"
        "        return this.Own();\n"
        "      end if;\n"
        "      return _v;\n"
        "    end;\n"
        "    set => do _v := value; end;\n"
        "  end;\n"
        "end B;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var b := new B(s);\n"
        "      t := t + b[1].Length + b[9].Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "1380\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// The indexer read through an interface: the itable slot holds +1.
// RED on the base: leaked 7290 B in 400 allocations over the 200 iterations.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           string_indexer_through_interface_spec_23_4_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public interface II\n"
        "  property [i: int]: string;\n"
        "end II;\n"
        "public class B: II\n"
        "  protected _v: string;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method Own(): string\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public property [i: int]: string\n"
        "    get => this.Own();\n"
        "    set => do _v := value; end;\n"
        "  end;\n"
        "end B;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var d := new B(s);\n"
        "      var b: II := d;\n"
        "      var r := b[1];\n"
        "      t := t + r.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// `b[1] += "x"` reads `b[1]` through the same getter; the compound owns that
// reference and drops it once the new value is computed. RED on the base:
// leaked 14780 B in 800 allocations (the read's reference, and the later
// `b[9]` read's).
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           string_indexer_compound_assignment_spec_6_6_17_6_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B\n"
        "  protected _v: string;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method Own(): string\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public property [i: int]: string\n"
        "    get => this.Own();\n"
        "    set => do _v := value; end;\n"
        "  end;\n"
        "end B;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var b := new B(s);\n"
        "      b[1] += \"x\";\n"
        "      t := t + b[9].Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "890\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// An extension-block member declared `T` whose body calls a generic function
// (`Plain(x: T): T => Program.Mk<T>(x);`) at `B<string>`. RED on the base:
// AddressSanitizer heap-buffer-overflow.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           t_extension_plain_echo_spec_26_4_28_3) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Own(): T\n"
        "    return _v;\n"
        "  end Own;\n"
        "end B;\n"
        "public extension B<T>\n"
        "  public method Plain(x: T): T => Program.Mk<T>(x);\n"
        "end extension;\n"
        "public class Program\n"
        "  public static method Mk<T>(x: T): T => x;\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var b := new B<string>(s);\n"
        "      var r := b.Plain(\"p\" + s);\n"
        "      t := t + r.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "890\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// A generic function `F<U>(b: B<U>): U` returning an extension member's
// `T`-typed result. The extension block's `T` is bound through the caller's
// substitution (`T := U := string`), not to the caller's unresolved `U`.
// RED on the base: the compiler emitted malformed IR (`ret i32` from a
// pointer-returning function) and stopped.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           t_generic_caller_of_delegating_extension_member_spec_26_4_28_3) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Own(): T\n"
        "    return _v;\n"
        "  end Own;\n"
        "end B;\n"
        "public extension B<T>\n"
        "  public method Tw(): T => this.Own();\n"
        "end extension;\n"
        "public class Program\n"
        "  static method F<U>(b: B<U>): U\n"
        "    return b.Tw();\n"
        "  end F;\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var b := new B<string>(s);\n"
        "      var r := Program.F<string>(b);\n"
        "      t := t + r.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// Bare-`T` member reads (extension method, property, block getter, indexer)
// passed to a callee that throws inside try/catch. RED on the base:
// AddressSanitizer heap-buffer-overflow.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           t_reads_across_a_throwing_callee_spec_28_3_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  private _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Get(): T\n"
        "    return _v;\n"
        "  end Get;\n"
        "  public property PA: T => this.Get();\n"
        "  public property PD: T\n"
        "    get => do\n"
        "      return _v;\n"
        "    end;\n"
        "  end PD;\n"
        "  public property [i: int]: T => this.Get();\n"
        "end B;\n"
        "public extension B<T>\n"
        "  public method Twice(): T => this.Get();\n"
        "  public method Echo(x: T): T\n"
        "    return x;\n"
        "  end Echo;\n"
        "end extension;\n"
        "public class Program\n"
        "  static method Boom(x: string, k: int): int\n"
        "    if k > 0 then\n"
        "      throw new InvalidOperationException(\"boom\");\n"
        "    end if;\n"
        "    return x.Length;\n"
        "  end Boom;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var b := new B<string>(s);\n"
        "      try\n"
        "        t := t + Boom(b.Twice(), i mod 2);\n"
        "      catch\n"
        "        InvalidOperationException => do t := t + 1; end\n"
        "      end try;\n"
        "      try\n"
        "        t := t + Boom(b.PA, i mod 2);\n"
        "      catch\n"
        "        InvalidOperationException => do t := t + 1; end\n"
        "      end try;\n"
        "      try\n"
        "        t := t + Boom(b.PD, i mod 2);\n"
        "      catch\n"
        "        InvalidOperationException => do t := t + 1; end\n"
        "      end try;\n"
        "      try\n"
        "        t := t + Boom(b[0], i mod 2);\n"
        "      catch\n"
        "        InvalidOperationException => do t := t + 1; end\n"
        "      end try;\n"
        "      try\n"
        "        t := t + Boom(b.Echo(\"e\" + s), i mod 2);\n"
        "      catch\n"
        "        InvalidOperationException => do t := t + 1; end\n"
        "      end try;\n"
        "      try\n"
        "        t := t + Boom(b.Get() + b.Twice(), i mod 2);\n"
        "      catch\n"
        "        InvalidOperationException => do t := t + 1; end\n"
        "      end try;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "3115\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// Bare-`T` member reads inside lambdas, called directly and from a generic
// function. RED on the base: leaked 7290 B in 400 allocations over the 200 iterations.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           t_member_reads_inside_lambdas_spec_28_3_27_5) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  private _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Get(): T\n"
        "    return _v;\n"
        "  end Get;\n"
        "  public property PA: T => this.Get();\n"
        "  public property [i: int]: T => this.Get();\n"
        "end B;\n"
        "public extension B<T>\n"
        "  public method Tw(): T => this.Get();\n"
        "  public method Echo(x: T): T\n"
        "    return x;\n"
        "  end Echo;\n"
        "end extension;\n"
        "public class Program\n"
        "  static method Ap<U>(f: () -> U): U => f();\n"
        "  static method InG<U>(b: B<U>, x: U): U\n"
        "    var f: () -> U := lambda() => b.Tw();\n"
        "    var g: () -> U := lambda() => b.PA;\n"
        "    var h: () -> U := lambda() => b[0];\n"
        "    var e: (U) -> U := lambda(y: U) => b.Echo(y);\n"
        "    var r := f();\n"
        "    var r2 := g();\n"
        "    var r3 := h();\n"
        "    return e(r);\n"
        "  end InG;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    var last := \"\";\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var b := new B<string>(s);\n"
        "      var r := Ap<string>(lambda() => b.Tw()) + Ap<string>(lambda() => b.PA) + Ap<string>(lambda() => b[0]) + Ap<string>(lambda() => b.Echo(s));\n"
        "      var r2 := s;\n"
        "      t := t + r.Length + r2.Length;\n"
        "      last := r + r2;\n"
        "    end for;\n"
        "    Console.WriteLine(last);\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "w199w199w199w199w199\n3450\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// `b?.P` over a virtual `P: T` at `B<string>`: §7.5's access "performs the
// access", so the slot is called at the receiver's instantiation and its +1
// is the reader's. RED on the base: the read was lowered at the erased
// placeholder type (`call i32 %slot(...)` wrapped as an `int?`) and the
// program failed IR verification.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           t_virtual_null_conditional_read_spec_7_5_28_3) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Own(): T\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public virtual property P: T => _v;\n"
        "end B;\n"
        "public class K<T>: B<T>\n"
        "  public constructor(v: T) base(v); end constructor;\n"
        "  public override property P: T\n"
        "    get => do\n"
        "      if _k > 5 then\n"
        "        return this.Own();\n"
        "      end if;\n"
        "      return _v;\n"
        "    end;\n"
        "  end P;\n"
        "end K;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var d := new K<string>(s);\n"
        "      var b: B<string> := d;\n"
        "      var r := b?.P;\n"
        "      if r is not null then\n"
        "        t := t + r.Length;\n"
        "      end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// An indexer read through a type-parameter bound (`e[1]`, `e: E`,
// `E: IHas<string>`), the indexer twin of the issue's bound-call shape. The
// read is judged on the indexer's declaration, not on the read's own type
// under the caller's substitution. RED on the base: leaked 7290 B in 400
// allocations.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           string_indexer_through_type_parameter_bound_spec_14_2_23_4_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public interface IHas<T>\n"
        "  readonly property [i: int]: T;\n"
        "end IHas;\n"
        "public class CS: IHas<string>\n"
        "  protected _v: string;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method Own(): string\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public property [i: int]: string => this.Own();\n"
        "end CS;\n"
        "public class Program\n"
        "  static method IdxB<E>(e: E): string where E: IHas<string>\n"
        "    return e[1];\n"
        "  end IdxB;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var d := new CS(s);\n"
        "      var r := Program.IdxB(d);\n"
        "      t := t + r.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// An indexer declared `string?` whose getter is a +1 producer: the indexer
// faces hand back +1 for `string?` as a property's block getter does. RED on
// the base: leaked 7290 B in 400 allocations.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           nullable_string_indexer_producer_read_spec_23_4_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B\n"
        "  protected _v: string?;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: string?) _v := v; end constructor;\n"
        "  public method Own(): string?\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public property [i: int]: string? => this.Own();\n"
        "end B;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      var ns: string? := s;\n"
        "      using var b := new B(ns);\n"
        "      var r := b[1];\n"
        "      if r is not null then\n"
        "        t := t + r.Length;\n"
        "      end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// `t ??= v` over an accessor-mediated target whose getter hands back +1 (a
// block getter, a producer-bodied indexer getter), current value non-null:
// §6.6's "`x ??= e` assigns `e` only when `x`'s current value is null" reads
// `x` through its getter, and the statement drops the reference it tested.
// RED on the base: leaked 7290 B in 400 allocations (one per statement).
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           coalescing_assignment_over_plus_one_getters_spec_6_6_7_7_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B\n"
        "  protected _v: string?;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: string?) _v := v; end constructor;\n"
        "  public method Own(): string?\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public property Q: string?\n"
        "    get => do\n"
        "      if _k > 5 then\n"
        "        return this.Own();\n"
        "      end if;\n"
        "      return _v;\n"
        "    end;\n"
        "    set => do\n"
        "      _v := value;\n"
        "    end;\n"
        "  end Q;\n"
        "  public property [i: int]: string?\n"
        "    get => this.Own();\n"
        "    set => do\n"
        "      _v := value;\n"
        "    end;\n"
        "  end;\n"
        "end B;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      var ns: string? := s;\n"
        "      using var b := new B(ns);\n"
        "      b.Q ??= \"zz\" + i.ToString();\n"
        "      b[1] ??= \"zz\" + i.ToString();\n"
        "      var r := b.Own();\n"
        "      if r is not null then\n"
        "        t := t + r.Length;\n"
        "      end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// `b?.P` over a virtual `P: string?`: the slot holds +1 for a `string?`
// getter as for a `string` one, and the `?.` read owns it as the `.` read
// does. RED on the base: leaked 7290 B in 400 allocations.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           nullable_string_virtual_null_conditional_read_spec_7_5_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B\n"
        "  protected _v: string;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method Own(): string\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public virtual property P: string? => _v;\n"
        "end B;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var b := new B(s);\n"
        "      var r := b?.P;\n"
        "      if r is not null then\n"
        "        t := t + r.Length;\n"
        "      end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// A virtual `string?` getter whose block body has a borrowing exit and a
// producing exit, read through the slot: every exit hands back +1. RED on the
// base: the slot wrapper retained on top of the producing exit and leaked
// 7290 B in 400 allocations.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           nullable_string_virtual_multi_exit_getter_spec_23_3_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B\n"
        "  protected _v: string;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method Own(): string\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public virtual property P: string? => _v;\n"
        "end B;\n"
        "public class K: B\n"
        "  public constructor(v: string) base(v); end constructor;\n"
        "  public override property P: string?\n"
        "    get => do\n"
        "      if _k > 5 then\n"
        "        return _v;\n"
        "      end if;\n"
        "      return this.Own();\n"
        "    end;\n"
        "  end P;\n"
        "end K;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var d := new K(s);\n"
        "      var b: B := d;\n"
        "      var r := b.P;\n"
        "      if r is not null then\n"
        "        t := t + r.Length;\n"
        "      end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// #10494's same-module repro: a generic implementer `CS<E>: IGet<E>` whose
// `Get(x: E): E` returns its parameter, called through `IGet<string>`.
// §28.3 callee-side clause 1: "returning a parameter copies the value" - the
// implementer mints the copy its slot caller owns. RED on the base: "refcount
// over-release (string)" abort. (The issue's cross-module form still fails
// on an importer-formed instance, #10567.)
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           issue_10494_same_module_generic_implementer_spec_28_3_clause_1) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public interface IGet<T>\n"
        "  method Get(x: T): T;\n"
        "end IGet;\n"
        "public class CS<E>: IGet<E>\n"
        "  public constructor() end constructor;\n"
        "  public method Get(x: E): E\n"
        "    return x;\n"
        "  end Get;\n"
        "end CS;\n"
        "public class Program\n"
        "  static method D3(e: IGet<string>, s: string): string\n"
        "    return e.Get(s);\n"
        "  end D3;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      var r := Program.D3(new CS<string>(), s);\n"
        "      t := t + r.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// FIX-FORWARD (rev-m45-ff4's refutation of fc057fa67). `DG<X>: B<X>` at
// `X = string` reading INHERITED `T` properties from its own code through
// every self receiver: `this.PA` in a block body, bare `PN`, `this.PH`,
// `base.PQ`, a bound `this.PU`. §12: a derived class inherits its base's
// members; §14.1: the base's `T` is the argument the inheritance clause
// names; §28.3 caller-side clause 3 / §28.9: the read yields a `string` of
// the reader's own. The getter bodies are written in `B`'s `T`, so the
// inlined body must be lowered — and its temporaries judged — under `B`'s
// instantiation, not under the reader's `{X = string}` (an argument
// temporary `this.Id(this.PA)`, an interpolation hole, an `if` expression's
// arms (§20), a generic call's explicit `<T>`).
// RED on the base: the lambda body `this.Get()` in `G` leaks (7.2 KB,
// `d_dg_get_lam`); the five direct reads are clean there. RED on fc057fa67,
// where `G` is clean and the direct reads leak 7.2 KB (MEASURED: the same
// program without `G` is clean on the base and leaks on fc057fa67).
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           derived_generic_self_reads_of_inherited_t_property_spec_12_14_1_28_3) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Get(): T\n"
        "    return _v;\n"
        "  end Get;\n"
        "  public method Id(x: T): T\n"
        "    return x;\n"
        "  end Id;\n"
        "  public property PA: T => this.Get();\n"
        "  public property PN: T => this.Id(this.PA);\n"
        "  public property PH: string => $\"<{this.Get()}>\";\n"
        "  public property PQ: T => (if _k > 5 then this.Get() else _v);\n"
        "  public property PU: T => Program.Mk<T>(this.Get());\n"
        "end B;\n"
        "public class DG<X>: B<X>\n"
        "  public constructor(v: X) base(v); end constructor;\n"
        "  public method I(): X\n"
        "    return this.PA;\n"
        "  end I;\n"
        "  public method J(): X => PN;\n"
        "  public method K(): string => this.PH;\n"
        "  public method L(): X => base.PQ;\n"
        "  public method M(): X\n"
        "    var u := this.PU;\n"
        "    return u;\n"
        "  end M;\n"
        "  public method G(): X\n"
        "    var f: () -> X := lambda() => this.Get();\n"
        "    return f();\n"
        "  end G;\n"
        "end DG;\n"
        "public class Program\n"
        "  public static method Mk<T>(x: T): T => x;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var d := new DG<string>(s);\n"
        "      t := t + d.I().Length + d.J().Length + d.K().Length + d.L().Length + d.M().Length;\n"
        "      t := t + d.G().Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "4540\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// The extension twin: `extension DG<X>` reading `B<T>`'s inherited getters
// through its receiver — `this.PA`, a bound bare `PN` in a block body,
// `this.PH`. §26.4 *Type-parameter binding*: the block's `X` is bound by the
// receiver's head `DG<X>`, whose inheritance clause names `B`'s `T` (§14.1).
// RED on the base: the lambda body `this.Get()` in `EG` leaks (7.2 KB,
// `d_ext_get_lam`). RED on fc057fa67, where `EG` is clean and the three
// direct reads leak 7.2 KB (MEASURED without `EG`: clean on the base, leak
// on fc057fa67).
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           extension_on_derived_generic_reads_inherited_t_property_spec_26_4_28_3) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Get(): T\n"
        "    return _v;\n"
        "  end Get;\n"
        "  public method Id(x: T): T\n"
        "    return x;\n"
        "  end Id;\n"
        "  public property PA: T => this.Get();\n"
        "  public property PN: T => this.Id(this.PA);\n"
        "  public property PH: string => $\"<{this.Get()}>\";\n"
        "  public property PQ: T => (if _k > 5 then this.Get() else _v);\n"
        "end B;\n"
        "public class DG<X>: B<X>\n"
        "  public constructor(v: X) base(v); end constructor;\n"
        "end DG;\n"
        "public extension DG<X>\n"
        "  public method EI(): X => this.PA;\n"
        "  public method EJ(): X\n"
        "    var q := PN;\n"
        "    return q;\n"
        "  end EJ;\n"
        "  public method EK(): string => this.PH;\n"
        "  public method EG(): X\n"
        "    var f: () -> X := lambda() => this.Get();\n"
        "    return f();\n"
        "  end EG;\n"
        "end extension;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var d := new DG<string>(s);\n"
        "      t := t + d.EI().Length + d.EJ().Length + d.EK().Length;\n"
        "      t := t + d.EG().Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "3160\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// The two-module twin: an app-local `DG<X>` over an IMPORTED `B<T>`. The
// getters cross the module boundary as exported accessors (§2.8.2); the
// reader's judgement is the same §28.3 one. RED on the base: the lambda
// body `this.Get()` in `G` leaks (7.2 KB). RED on fc057fa67, where `G` is
// clean and the three direct reads leak 7.2 KB (MEASURED without `G`: clean
// on the base, leak on fc057fa67).
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           two_module_derived_generic_reads_imported_t_property_spec_2_8_2_28_3) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib",
                    "module Lib;\n"
                    "public class B<T>\n"
                    "  protected _v: T;\n"
                    "  protected _k: int := 1;\n"
                    "  public constructor(v: T) _v := v; end constructor;\n"
                    "  public method Get(): T\n"
                    "    return _v;\n"
                    "  end Get;\n"
                    "  public method Id(x: T): T\n"
                    "    return x;\n"
                    "  end Id;\n"
                    "  public property PA: T => this.Get();\n"
                    "  public property PN: T => this.Id(this.PA);\n"
                    "  public property PH: string => $\"<{this.Get()}>\";\n"
                    "  public property PQ: T => (if _k > 5 then this.Get() else _v);\n"
                    "end B;\n"});
    mods.push_back({"App",
                    "module App;\n"
                    "import Lib;\n"
                    "public class DG<X>: B<X>\n"
                    "  public constructor(v: X) base(v); end constructor;\n"
                    "  public method I(): X\n"
                    "    return this.PA;\n"
                    "  end I;\n"
                    "  public method K(): string => this.PH;\n"
                    "  public method L(): X => base.PQ;\n"
                    "  public method G(): X\n"
                    "    var f: () -> X := lambda() => this.Get();\n"
                    "    return f();\n"
                    "  end G;\n"
                    "end DG;\n"
                    "public class Prog\n"
                    "  public static method Main(): int\n"
                    "    var t := 0;\n"
                    "    for var i in 0..<200 do\n"
                    "      var s := \"w\" + i.ToString();\n"
                    "      using var d := new DG<string>(s);\n"
                    "      t := t + d.I().Length + d.K().Length + d.L().Length;\n"
                    "      t := t + d.G().Length;\n"
                    "    end for;\n"
                    "    Console.WriteLine(t);\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Prog;\n"});
    JitResult r =
        bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranWith(r, "3160\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// A lambda in `DG<X>` whose body reads the inherited `T` PROPERTY: §27.5, a
// lambda body's `this` is the enclosing method's; the closure's `X` result
// is the reader's own `string` (§28.3 caller-side clause 3). RED on the
// base AND on fc057fa67: 7.2 KB leaked (the lambda's return was judged
// with no receiver instantiation at all).
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           lambda_in_derived_generic_reads_inherited_t_property_spec_27_5_28_3) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Get(): T\n"
        "    return _v;\n"
        "  end Get;\n"
        "  public property PA: T => this.Get();\n"
        "end B;\n"
        "public class DG<X>: B<X>\n"
        "  public constructor(v: X) base(v); end constructor;\n"
        "  public method I(): X\n"
        "    var f: () -> X := lambda() => this.PA;\n"
        "    return f();\n"
        "  end I;\n"
        "end DG;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var d := new DG<string>(s);\n"
        "      var r := d.I();\n"
        "      t := t + r.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// A generic method `F<U>` consuming `B<U>`'s `T` results in its OWN
// vocabulary: a lambda body, a call argument, a constructor argument, a
// reassigned `U` local, an `if` expression whose arms meet at `U` (§20) and
// a returned `if`. §28.3 clause 1 keys the rule on the DECLARED type "at
// every call site, instantiation and callee kind": each consumer must ask
// whether its `U` is `string` here, not whether the spelled type is. RED on
// the base (7.1 KB leaked) and on fc057fa67 (7.2 KB).
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           generic_caller_consumes_t_results_in_its_own_vocabulary_spec_28_3_20) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Get(): T\n"
        "    return _v;\n"
        "  end Get;\n"
        "  public method LenT(x: T): int\n"
        "    return 3;\n"
        "  end LenT;\n"
        "  public property PA: T => this.Get();\n"
        "end B;\n"
        "public class Cell<T>\n"
        "  public V: T;\n"
        "  public constructor(v: T) V := v; end constructor;\n"
        "end Cell;\n"
        "public class Hold<T>\n"
        "  public S: T;\n"
        "  public constructor(v: T) S := v; end constructor;\n"
        "end Hold;\n"
        "public class Program\n"
        "  static method F<U>(b: B<U>, h: Hold<U>, k: int): U\n"
        "    var f: () -> U := lambda() => b.PA;\n"
        "    var n := b.LenT(b.Get());\n"
        "    using var c := new Cell<U>(b.Get());\n"
        "    var g := h.S;\n"
        "    g := b.Get();\n"
        "    var q := (if k > n then f() else g);\n"
        "    return (if k > 100 then q else b.Get());\n"
        "  end F;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var d := new B<string>(s);\n"
        "      using var h := new Hold<string>(\"h\" + i.ToString());\n"
        "      t := t + Program.F<string>(d, h, i).Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// `string.ToString()` is the identity (stdlib §9.6 `String`:
// "public pure override method ToString(): string;  // returns this"), so
// `e.ToString()` is as much a +1 producer as `e` is: a concatenation, and
// a `T`-returning call at `T = string`.
// RED on the base (7.4 KB leaked: the concatenation's temporary) and on
// fc057fa67 (14.7 KB: both).
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           identity_tostring_of_a_plus_one_string_spec_28_3_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Get(): T\n"
        "    return _v;\n"
        "  end Get;\n"
        "end B;\n"
        "public class Program\n"
        "  static method F(b: B<string>, s: string): int\n"
        "    var y := (s + \"x\").ToString();\n"
        "    var z := b.Get().ToString();\n"
        "    return y.Length + z.Length;\n"
        "  end F;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var d := new B<string>(s);\n"
        "      t := t + Program.F(d, s);\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "1580\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// A TYPED receiver inside a derived generic whose base clause wraps its own
// same-named parameter (`DY<T>: B<Two<T>>`, §14.1 *Instantiation and its
// site*: the base clause names `B<Two<T>>`). The read site installs `B`'s
// instantiation `{T = Two<int>}` for the inlined getter body; a per-member
// recovery inside the body then walked from the READING method's class
// (`DY`) under those maps and resolved the base clause a second time, to
// `B<Two<Two<int>>>` — `_after` and `_s` were read past a `_v` twice as
// large. RED on the base, on fc057fa67 and on this lane's first fix-forward
// (a SEGV under ASan; `o.PF` alone prints 0) — #10669. The first
// fix-forward gave the SELF receivers (`this.PF`, bare, `base.PF`) the same
// defect by installing the declaring class's maps for them too; they are
// the corpus control `wrapped_derived_generic_self_reads_inherited_getters`.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           typed_receiver_reads_inherited_getters_in_wrapped_derived_generic_spec_14_1) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public record Two<E>(A: E, B: E);\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  protected _after: int := 41;\n"
        "  protected _s: string := \"tail\";\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method After(): int\n"
        "    return _after;\n"
        "  end After;\n"
        "  public method Tail(): string\n"
        "    return _s;\n"
        "  end Tail;\n"
        "  public property PF: int => _after;\n"
        "  public property PM: int => this.After();\n"
        "  public property PS: string => _s;\n"
        "  public property PT: string => this.Tail();\n"
        "end B;\n"
        "public class DY<T>: B<Two<T>>\n"
        "  public W: T;\n"
        "  public constructor(c: Two<T>, w: T) base(c); W := w; end constructor;\n"
        "  public method I(o: DY<T>): int => o.PF + o.PM + o.PS.Length + o.PT.Length;\n"
        "end DY;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      using var d := new DY<int>(new Two<int>(3, 4), 5);\n"
        "      using var e := new DY<long>(new Two<long>(3, 4), 5);\n"
        "      t := t + d.I(d) + e.I(e);\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "36000\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// A TYPED receiver reading a getter whose body reaches the GRANDPARENT's
// members (`DG<X>: B<X>`, `B<T>: A<T>`, `A<S>`): inside `B`'s inlined body
// (`{T = string}`) the calls to `A`'s `GA(): S` / `CA(x: S)` recovered `S`
// by walking from the reading class `DG` — whose `X` those maps do not bind
// — and ran at the erased instantiation. RED on the base (`o.PAG`: IR
// verification failure) and on fc057fa67 (`o.PAC` too: the read-face rule
// released the erased `i32` result as a string).
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           typed_receiver_getter_reaches_grandparent_members_spec_14_1_28_3) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class A<S>\n"
        "  protected _a: S;\n"
        "  public constructor(a: S) _a := a; end constructor;\n"
        "  public method GA(): S\n"
        "    return _a;\n"
        "  end GA;\n"
        "  public method CA(x: S): int\n"
        "    return 5;\n"
        "  end CA;\n"
        "end A;\n"
        "public class B<T>: A<T>\n"
        "  public constructor(v: T) base(v); end constructor;\n"
        "  public property PAG: T => this.GA();\n"
        "  public property PAC: int => this.CA(this.GA()) + CA(_a);\n"
        "end B;\n"
        "public class DG<X>: B<X>\n"
        "  public constructor(c: X) base(c); end constructor;\n"
        "  public method I(o: DG<X>): int => o.PAC;\n"
        "  public method J(o: DG<X>): X => o.PAG;\n"
        "end DG;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      using var d := new DG<string>(\"a\" + i.ToString());\n"
        "      t := t + d.I(d) + d.J(d).Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "2690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// CONTROL 1 (green on the base). `F<U>(b: B<U>, x: U): U` returning an
// extension member's `T`-typed result. The callee's mint and the caller's
// transfer must be judged under ONE substitution. RED under the wrong fix
// "mint under the extension block's own `T`, transfer under the caller's `U`"
// (fix-forward 3, 6db05d2d5): `refcount over-release (string)`, because the
// uncomposed binding `T := U` made the member's body skip the mint while
// `F`'s return transferred it.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           control_generic_caller_of_extension_member_spec_26_4_28_3) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Own(): T\n"
        "    return _v;\n"
        "  end Own;\n"
        "end B;\n"
        "public extension B<T>\n"
        "  public method Echo(x: T): T\n"
        "    return x;\n"
        "  end Echo;\n"
        "end extension;\n"
        "public class Program\n"
        "  static method F<U>(b: B<U>, x: U): U\n"
        "    return b.Echo(x);\n"
        "  end F;\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var b := new B<string>(s);\n"
        "      var r := Program.F<string>(b, s);\n"
        "      t := t + r.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// CONTROL 2 (green on the base). A `T`-typed block indexer with a +1 exit and
// a borrow exit, both taken. RED under the wrong fix "classify the indexer
// read +1 without normalizing the getter's exits" (fix-forward 3, 6db05d2d5):
// a leak on the +1 exit.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_string_return_leak_10459,
           control_t_indexer_multi_exit_block_spec_23_4_28_3) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  protected _k: int := 1;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Own(): T\n"
        "    return _v;\n"
        "  end Own;\n"
        "  public property [i: int]: T\n"
        "    get => do\n"
        "      if i > 5 then\n"
        "        return this.Own();\n"
        "      end if;\n"
        "      return _v;\n"
        "    end;\n"
        "  end;\n"
        "end B;\n"
        "public class Program\n"
        "  static method Len(x: string): int\n"
        "    return x.Length;\n"
        "  end Len;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var b := new B<string>(s);\n"
        "      t := t + b[1].Length + b[9].Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "1380\n");
    assertNoLeak(r);
}
