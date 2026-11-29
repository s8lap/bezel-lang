// Regression tests for issue #9871 (and its root cause #8734): a `string?`
// +1 producer under the postfix null-forgiving operator `!` leaked its string.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §7.8 / §17.8 (v0.360): `e!` asserts non-null and yields the value
//     of `e` -- the same string, not a new reference.
//   * spec §28.9 (v0.360): a returned `string` / `string?` is the caller's
//     own reference, released exactly once after its use.
//   * stdlib §5 (v0.360): `FirstOrNull` / `LastOrNull` return "the element,
//     sourced from the receiver"; the method that returns it hands the
//     caller a +1 copy (§28.9).
//
// THE DEFECT (MEASURED on r30-c1 under ASan, 200 iterations): every row below
// except the two controls leaked one string per iteration. The issue's
// reading (the `string?` RETURN path counts once too often) is not what
// happens: `Get(i)` returns exactly one reference, and `(Get(i) ?? "")` and
// `var q := Get(i); q!` are clean. The caller's `isPlusOneStringProducer` did
// not look through `!`, so every consumer of `Get(i)!` -- `.Length`, a bind,
// an argument, a concatenation, an interpolation hole, a comparison, a `for`
// source, a `return`, a builtin argument, the `Array` fill -- took it for a
// borrow and never released the +1. The same holds for any +1 `string?`
// producer under `!` (#8734: `h.MintQ()!`, `h?.MintQ()!`, `fq(h)!`).
//
// THE FIX: `isPlusOneStringProducer` looks through a postfix `!` whose
// operand is a `string` +1 producer (a named `s!` stays a borrow).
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

// A counted user `IEnumerable<string>` (`SGen` / `SEn`), a `Box`, and `H`
// whose `MintQ(): string?` returns a fresh concatenation.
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
    "end BGen;\n"
    "public class H\n"
    "  private _n: int;\n"
    "  public constructor(n: int) _n := n; end constructor;\n"
    "  public method MintQ(): string? return \"KQ\" + _n.ToString(); end MintQ;\n"
    "end H;\n";

// `members` are Program's, `pre` runs before the 200-iteration loop and
// `body` inside it (`i` the counter, `acc` the printed accumulator).
std::string prog(const std::string& members, const std::string& body,
                 const std::string& pre = "") {
    return kSources + "public class Program\n" + members +
           "  public static method Take(s: string): int => s.Length;\n"
           "  public static method Main(): int\n"
           "    var acc := 0;\n"
           "    var h := new H(7);\n" + pre +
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

// Clean run, exact stdout, and no LeakSanitizer / ASan report.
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

// The `Get` members most rows share: a `FirstOrNull` / `LastOrNull` local,
// returned.
const std::string kGetLocal =
    "  public static method Get(i: int): string?\n"
    "    var s := new SGen(\"r\" + i.ToString(), 2).FirstOrNull();\n"
    "    return s;\n"
    "  end Get;\n";
const std::string kGetLocalLast =
    "  public static method Get(i: int): string?\n"
    "    var s := new SGen(\"r\" + i.ToString(), 2).LastOrNull();\n"
    "    return s;\n"
    "  end Get;\n";

}  // namespace

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           issue_repro_first_or_null_local_returned_then_banged) {
    // per stdlib §5 FirstOrNull, §7.8, §28.9 (v0.360): the #9871 repro
    expectNoLeak(prog(kGetLocal,
                 "      acc := acc + Get(i)!.Length;\n"),
                 "690\n"
                 "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           last_or_null_local_returned_then_banged) {
    // per stdlib §5 LastOrNull, §7.8, §28.9 (v0.360)
    expectNoLeak(prog(kGetLocalLast,
                 "      acc := acc + Get(i)!.Length;\n"),
                 "690\n"
                 "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           arrow_first_or_null_then_banged) {
    // per §22.2, §7.8, §28.9 (v0.360)
    expectNoLeak(prog("  public static method Get(i: int): string? => new SGen(\"r\" + i.ToString(), 2).FirstOrNull();\n",
                 "      acc := acc + Get(i)!.Length;\n"),
                 "690\n"
                 "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           named_receiver_first_or_null_then_banged) {
    // per stdlib §5 FirstOrNull, §7.8, §28.9 (v0.360)
    expectNoLeak(prog("  public static method Get(i: int): string?\n"
                 "    var g := new SGen(\"r\" + i.ToString(), 2);\n"
                 "    return g.FirstOrNull();\n"
                 "  end Get;\n",
                 "      acc := acc + Get(i)!.Length;\n"),
                 "690\n"
                 "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           banged_result_bound_to_local) {
    // per §7.8, §28.9 (v0.360): the local takes the +1
    expectNoLeak(prog(kGetLocal,
                 "      var t := Get(i)!;\n"
                 "      acc := acc + t.Length;\n"),
                 "690\n"
                 "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           banged_result_as_call_argument) {
    // per §7.8, §28.9 (v0.360)
    expectNoLeak(prog(kGetLocal,
                 "      acc := acc + Take(Get(i)!);\n"),
                 "690\n"
                 "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           banged_result_in_concatenation) {
    // per §7.8, §28.9 (v0.360)
    expectNoLeak(prog(kGetLocal,
                 "      acc := acc + (Get(i)! + \"x\").Length;\n"),
                 "890\n"
                 "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           banged_result_in_interpolation) {
    // per §7.8, §28.9 (v0.360)
    expectNoLeak(prog(kGetLocal,
                 "      acc := acc + $\"<{Get(i)!}>\".Length;\n"),
                 "1090\n"
                 "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           banged_result_compared) {
    // per §7.8, §28.9 (v0.360)
    expectNoLeak(prog(kGetLocal,
                 "      if Get(i)! <> \"zz\" then acc := acc + 1; end if;\n"),
                 "200\n"
                 "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           banged_result_as_for_source) {
    // per §7.8, §29.2, §28.9 (v0.360)
    expectNoLeak(prog(kGetLocal,
                 "      for var c in Get(i)! do acc := acc + 1; end for;\n"),
                 "690\n"
                 "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           banged_result_returned_by_an_arrow) {
    // per §22.2, §7.8, §28.9 (v0.360): the `return` operand transfers
    // the +1
    expectNoLeak(prog(kGetLocal +
                 "  public static method Wrap(i: int): string => Get(i)!;\n",
                 "      acc := acc + Wrap(i).Length;\n"),
                 "690\n"
                 "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           banged_result_as_builtin_argument) {
    // per §7.8, §28.9, stdlib Array.Contains (v0.360)
    expectNoLeak(prog(kGetLocal,
                 "      if lst.Contains(Get(i)!) then acc := acc + 1; end if;\n",
                 "    var lst: Array<string> := [\"zz\"];\n"),
                 "0\n"
                 "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           banged_result_as_array_fill) {
    // per §7.8, §28.9, stdlib Array constructor (v0.360)
    expectNoLeak(prog(kGetLocal,
                 "      var a := new Array<string>(3, Get(i)!);\n"
                 "      acc := acc + a[2].Length;\n"),
                 "690\n"
                 "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           banged_concatenation_producer_issue_8734) {
    // per §7.8, §28.3, §28.9 (v0.360): the #8734 repro
    expectNoLeak(prog("",
                 "      var t := h.MintQ()!;\n"
                 "      acc := acc + t.Length;\n"),
                 "600\n"
                 "gen 0 0 en 0 0\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           banged_safe_navigation_call_result) {
    // per §7.5 `?.`, §7.8, §28.9 (v0.360)
    expectNoLeak(prog("",
                 "      acc := acc + h?.MintQ()!.Length;\n"),
                 "600\n"
                 "gen 0 0 en 0 0\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           banged_coalesced_result) {
    // per §7.7 `??`, §7.8, §28.9 (v0.360)
    expectNoLeak(prog("",
                 "      acc := acc + (h.MintQ() ?? \"zz\")!.Length;\n"),
                 "600\n"
                 "gen 0 0 en 0 0\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           banged_function_value_result) {
    // per §7.8, §27.5, §28.9 (v0.360)
    expectNoLeak(prog("",
                 "      acc := acc + fq(h)!.Length;\n",
                 "    var fq: (H) -> string? := lambda(x: H) => x.MintQ();\n"),
                 "600\n"
                 "gen 0 0 en 0 0\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           control_coalesced_result_is_not_released_twice) {
    // per §7.7 `??`, §28.9 (v0.360). CONTROL, green on r30-c1
    expectNoLeak(prog(kGetLocal,
                 "      acc := acc + (Get(i) ?? \"\").Length;\n"),
                 "690\n"
                 "gen 200 200 en 200 200\n");
}

BEZEL_TEST(codegen_bang_string_producer_release_9871,
           control_banged_named_local_stays_a_borrow) {
    // per §7.8, §17.8, §28.9 (v0.360). CONTROL, green on r30-c1: `q!`
    // borrows `q`
    expectNoLeak(prog(kGetLocal,
                 "      var q := Get(i);\n"
                 "      acc := acc + q!.Length;\n"),
                 "690\n"
                 "gen 200 200 en 200 200\n");
}
