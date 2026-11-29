// Regression tests for issue #9874: an EXPRESSION-bodied (arrow) GENERIC
// method whose declared result is `string` / `string?` handed its caller a +0
// borrow the caller released as a +1.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §22.2 (v0.360): "`=> expression` replaces the block" -- the arrow
//     body IS the method's `return` operand, so it hands back what
//     `return <expr>;` hands back.
//   * spec §28.9 (v0.360): a returned `string` is the caller's own reference
//     (the caller releases it once after its use).
//   * spec §28.3.11 *Unbound owned temporaries* / *The return slot* (v0.360):
//     the receiver temporary of `new SGen(v).First()` is disposed at the end
//     of its full expression, after the return slot took its reference.
//   * stdlib §5 (v0.360): `First` / `Last` / `ElementAt` / `Single` /
//     `FirstOrNull` / `LastOrNull` return "the element, sourced from the
//     receiver" -- a borrow of the receiver's string.
//
// THE DEFECT (MEASURED on r30-c1 under ASan, 200 iterations): every
// non-bare-type-parameter row below aborted "refcount over-release (string)"
// or reported a heap-use-after-free. A generic arrow body is INLINED into its
// caller (`emitInlineGenericMethod`), and that face had the closure +1 mint
// (#8141) but not the string one that emitMethodBody's arrow arm (#694) and
// the block twin's `return` both take; the caller's
// `isUserMethodStringReturnCall` classification still released the result.
//
// THE FIX: the inlined arrow face mints a declared `string` / `string?`
// result under the same transfer exclusions as emitMethodBody's arrow arm
// (a +1 producer body or an owned local transfers its own reference; a bare
// `T` result is minted at the call site instead), holds the body's K8
// boundary so a thunk discharges the receiver temporary after the mint, and
// the generic-extension method-reference thunk no longer mints a second time.
//
// Rows go through `runAotChecked` (generated-code ASan) and assert
// LeakSanitizer counted nothing; every row loops 200x and prints the
// constructor/destructor counts of the generator and its enumerator.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::runAotChecked;

namespace {

// A counted user `IEnumerable<string>` (`SGen`, yielding its `_v` `_n` times
// through `SEn`), a `Box` with a string field, and their counters.
const std::string kSources =
    "module Conf;\n"
    "public class Ctr\n"
    "  public static GenNew: int := 0;\n"
    "  public static GenDel: int := 0;\n"
    "  public static EnNew: int := 0;\n"
    "  public static EnDel: int := 0;\n"
    "end Ctr;\n"
    "public class SEn: IEnumerator<string>\n"
    "  private _i: int := 0;\n"
    "  private _n: int;\n"
    "  private _v: string;\n"
    "  public constructor(v: string, n: int) _v := v; _n := n; Ctr.EnNew := Ctr.EnNew + 1; end constructor;\n"
    "  public method MoveNext(): bool\n"
    "    if _i >= _n then return false; end;\n"
    "    _i := _i + 1;\n"
    "    return true;\n"
    "  end MoveNext;\n"
    "  public property Current: string => _v;\n"
    "  destructor\n"
    "    Ctr.EnDel := Ctr.EnDel + 1;\n"
    "  end destructor;\n"
    "end SEn;\n"
    "public class SGen: IEnumerable<string>\n"
    "  private _v: string;\n"
    "  private _n: int;\n"
    "  public constructor(v: string, n: int) _v := v; _n := n; Ctr.GenNew := Ctr.GenNew + 1; end constructor;\n"
    "  public method GetEnumerator(): owned IEnumerator<string>\n"
    "    return new SEn(_v, _n);\n"
    "  end GetEnumerator;\n"
    "  destructor\n"
    "    Ctr.GenDel := Ctr.GenDel + 1;\n"
    "  end destructor;\n"
    "end SGen;\n"
    "public class Box\n"
    "  public Name: string;\n"
    "  public constructor(n: string) Name := n; end constructor;\n"
    "end Box;\n"
    "public class BEn: IEnumerator<Box>\n"
    "  private _i: int := 0;\n"
    "  private _b: Box;\n"
    "  public constructor(b: Box) _b := b; end constructor;\n"
    "  public method MoveNext(): bool\n"
    "    if _i >= 2 then return false; end;\n"
    "    _i := _i + 1;\n"
    "    return true;\n"
    "  end MoveNext;\n"
    "  public property Current: Box => _b;\n"
    "end BEn;\n"
    "public class BGen: IEnumerable<Box>\n"
    "  private owned _b: Box;\n"
    "  public constructor(v: string) _b := new Box(v); Ctr.GenNew := Ctr.GenNew + 1; end constructor;\n"
    "  public method GetEnumerator(): owned IEnumerator<Box>\n"
    "    return new BEn(_b);\n"
    "  end GetEnumerator;\n"
    "  destructor\n"
    "    Ctr.GenDel := Ctr.GenDel + 1;\n"
    "  end destructor;\n"
    "end BGen;\n";

// A generic class with an instance arrow, and a class with a generic
// instance arrow.
const std::string kHold =
    "public class Hold<T>\n"
    "  public constructor() end constructor;\n"
    "  public method Get(i: int): string => new SGen(\"h\" + i.ToString(), 2).First();\n"
    "end Hold;\n"
    "public class Inst\n"
    "  public constructor() end constructor;\n"
    "  public method Get<T>(i: int, t: T): string => new SGen(\"m\" + i.ToString(), 2).Last();\n"
    "end Inst;\n";

// A generic extension block (§26.5) with string-returning arrows.
const std::string kExt =
    "extension Array<T>\n"
    "  public method Pick(i: int): string => new SGen(\"x\" + i.ToString(), 2).First();\n"
    "  public method Echo(s: string): string => s;\n"
    "end;\n";
const std::string kArrayLocal = "    var a: Array<int> := [1, 2];\n";

// `decls` precede Program, `members` are Program's, `body` runs inside the
// 200-iteration loop (`i` the counter, `acc` the printed accumulator).
std::string prog(const std::string& decls, const std::string& members,
                 const std::string& body, const std::string& pre = "") {
    return kSources + decls + "public class Program\n" + members +
           "  public static method Main(): int\n"
           "    var acc := 0;\n" + pre +
           "    for var i in 0..<200 do\n" + body +
           "    end for;\n"
           "    Console.WriteLine(acc);\n"
           "    Console.WriteLine($\"gen {Ctr.GenNew} {Ctr.GenDel} en "
           "{Ctr.EnNew} {Ctr.EnDel}\");\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// Clean run, exact stdout, and no LeakSanitizer report.
void expectNoLeak(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    unsigned long long bytes = 0, allocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs);
    BEZEL_EXPECT_FALSE(sawSummary);
    BEZEL_EXPECT_TRUE(text.find("LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    if (sawSummary || r.exitCode != 0) std::cerr << text;
}

}  // namespace

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           static_arrow_first_over_unbound_temporary_issue_repro) {
    // per §22.2, §28.3.11, stdlib §5 First (v0.360): the #9874 repro
    expectNoLeak(prog("",
                      "  public static method Get<T>(i: int, t: T): string => new SGen(\"g\" + i.ToString(), 2).First();\n",
                      "      acc := acc + Get<int>(i, 1).Length;\n"),
                 "690\n" "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           static_arrow_last_over_unbound_temporary) {
    // per stdlib §5 Last (v0.360)
    expectNoLeak(prog("",
                      "  public static method Get<T>(i: int, t: T): string => new SGen(\"g\" + i.ToString(), 2).Last();\n",
                      "      acc := acc + Get<int>(i, 1).Length;\n"),
                 "690\n" "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           static_arrow_element_at_over_unbound_temporary) {
    // per stdlib §5 ElementAt (v0.360)
    expectNoLeak(prog("",
                      "  public static method Get<T>(i: int, t: T): string => new SGen(\"g\" + i.ToString(), 3).ElementAt(1);\n",
                      "      acc := acc + Get<int>(i, 1).Length;\n"),
                 "690\n" "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           static_arrow_single_over_unbound_temporary) {
    // per stdlib §5 Single (v0.360)
    expectNoLeak(prog("",
                      "  public static method Get<T>(i: int, t: T): string => new SGen(\"g\" + i.ToString(), 1).Single();\n",
                      "      acc := acc + Get<int>(i, 1).Length;\n"),
                 "690\n" "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           generic_class_instance_arrow_first) {
    // per §22.2, §14.1 (v0.360): an instance arrow of a generic class
    expectNoLeak(prog(kHold,
                      "",
                      "      var h := new Hold<int>();\n"
                "      acc := acc + h.Get(i).Length;\n"),
                 "690\n" "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           generic_instance_method_arrow_last) {
    // per §22.2, §14.1 (v0.360): a generic instance method
    expectNoLeak(prog(kHold,
                      "",
                      "      var m := new Inst();\n"
                "      acc := acc + m.Get<bool>(i, true).Length;\n"),
                 "690\n" "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           static_arrow_first_as_nested_call_argument) {
    // per §28.3.11 (v0.360): the result as another call's argument
    expectNoLeak(prog("",
                      "  public static method Get<T>(i: int, t: T): string => new SGen(\"g\" + i.ToString(), 2).First();\n"
               "    public static method Take(s: string): int => s.Length;\n",
                      "      acc := acc + Take(Get<int>(i, 1));\n"),
                 "690\n" "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           static_arrow_first_bound_to_local) {
    // per §28.9 (v0.360): the result bound to a local
    expectNoLeak(prog("",
                      "  public static method Get<T>(i: int, t: T): string => new SGen(\"g\" + i.ToString(), 2).First();\n",
                      "      var s := Get<int>(i, 1);\n"
                "      acc := acc + s.Length;\n"),
                 "690\n" "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           static_arrow_first_or_null_through_coalesce) {
    // per stdlib §5 FirstOrNull, §7.7 `??` (v0.360)
    expectNoLeak(prog("",
                      "  public static method Get<T>(i: int, t: T): string? => new SGen(\"g\" + i.ToString(), 2).FirstOrNull();\n",
                      "      acc := acc + (Get<int>(i, 1) ?? \"\").Length;\n"),
                 "690\n" "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           static_arrow_last_or_null_bound_then_coalesced) {
    // per stdlib §5 LastOrNull, §7.7 `??` (v0.360)
    expectNoLeak(prog("",
                      "  public static method Get<T>(i: int, t: T): string? => new SGen(\"g\" + i.ToString(), 2).LastOrNull();\n",
                      "      var s := Get<int>(i, 1);\n"
                "      acc := acc + (s ?? \"\").Length;\n"),
                 "690\n" "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           static_arrow_returning_a_field_borrow) {
    // per §22.2, §28.9 (v0.360): `=> b.Name` hands back a +1 copy of a
    // field the box still owns
    expectNoLeak(prog("",
                      "  public static method Get<T>(b: Box, t: T): string => b.Name;\n",
                      "      var b := new Box(\"b\" + i.ToString());\n"
                "      acc := acc + Get<int>(b, 1).Length + b.Name.Length;\n"),
                 "1380\n" "gen 0 0 en 0 0\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           static_arrow_returning_its_parameter) {
    // per §22.2, §28.9 (v0.360): `=> s` over a +1 argument temporary
    expectNoLeak(prog("",
                      "  public static method Get<T>(s: string, t: T): string => s;\n",
                      "      acc := acc + Get<int>(\"p\" + i.ToString(), 1).Length;\n"),
                 "690\n" "gen 0 0 en 0 0\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           method_reference_to_static_arrow_returning_a_field) {
    // per §27.6, §22.2, §28.9 (v0.360): through a method-reference thunk
    expectNoLeak(prog("",
                      "  public static method Get<T>(b: Box, t: T): string => b.Name;\n",
                      "      var b := new Box(\"b\" + i.ToString());\n"
                "      var f := Program.Get<int>;\n"
                "      acc := acc + f(b, 1).Length + b.Name.Length;\n"),
                 "1380\n" "gen 0 0 en 0 0\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           generic_extension_block_arrow_first) {
    // per §26.5, §22.2, stdlib §5 First (v0.360)
    expectNoLeak(prog(kExt,
                      "",
                      "      acc := acc + a.Pick(i).Length;\n", kArrayLocal),
                 "690\n" "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           generic_extension_block_arrow_returning_its_parameter) {
    // per §26.5, §22.2, §28.9 (v0.360)
    expectNoLeak(prog(kExt,
                      "",
                      "      acc := acc + a.Echo(\"p\" + i.ToString()).Length;\n", kArrayLocal),
                 "690\n" "gen 0 0 en 0 0\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           control_extension_method_reference_mints_once) {
    // per §27.6, §28.9 (v0.360). CONTROL, green on r30-c1: the extension
    // thunk's own mint (#8121) and the new inline mint must not BOTH
    // fire (measured: a leak with the inline mint alone)
    expectNoLeak(prog(kExt,
                      "",
                      "      var f: (string) -> string := a.Echo;\n"
                "      acc := acc + f(\"p\" + i.ToString()).Length;\n", kArrayLocal),
                 "690\n" "gen 0 0 en 0 0\n");
}

BEZEL_TEST(codegen_generic_arrow_inline_string_return_9874,
           control_bare_type_parameter_arrow_mints_once) {
    // per §28.3 *Bare-type-parameter returns*, §28.9 (v0.360). CONTROL,
    // green on r30-c1: `Id<T>(x: T): T => x` at `string` is minted at
    // the call site only
    expectNoLeak(prog("",
                      "  public static method Id<T>(x: T): T => x;\n",
                      "      var p := \"x\" + i.ToString();\n"
                "      var q := Id<string>(p);\n"
                "      acc := acc + q.Length + p.Length;\n"),
                 "1380\n" "gen 0 0 en 0 0\n");
}
