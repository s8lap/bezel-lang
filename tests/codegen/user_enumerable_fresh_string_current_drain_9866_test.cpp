// Regression tests for issue #9866 -- the stdlib §5 terminal drain over a user
// `IEnumerable<string>` whose enumerator's `Current` produces a FRESH string
// (`_p + _i.ToString()`) leaked every element, even over a named local.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §29.1 (v0.360): `IEnumerator<T>.Current` is a borrow the
//     enumerator owns -- the reader takes its own reference to keep one.
//   * spec §28.9 / §28.11: a runtime-managed reference (a `string`) is
//     released exactly once; an `Array<string>` slot is a +1 its array gives
//     back when it is freed.
//   * stdlib §5 (v0.360): the element terminals return "the element, sourced
//     from the receiver"; `ToArray` returns a fresh `owned` array.
//
// THE DEFECT (MEASURED on r30-c1, `bezelc --sanitize=address`): a getter whose
// result is a fresh +1 string (an expression over a concatenation, a
// block-bodied getter) handed the drain a +1 that the drain ALSO retained on
// top of, so every element was retained twice and released once: 22470 B in
// 1200 allocations per 200 `Count()` calls.
//
// THE SPELLING (fix #11133, §11.2, v0.377): `IEnumerator<T>` declares
// `readonly property Current: T` (§29.1), and §11.2 (v0.377) says "a method
// `Current()` does not implement the `Current` of `IEnumerator<T>`". So the
// method form is REFUSED at the class that lists the head — the last row
// below pins that refusal — and the rows that carry the fresh-string
// behaviour spell `Current` as the PROPERTY the protocol names.
//
// THE FIX makes the §29.11 wrapper's `Current` the borrow §29.1 describes: it
// holds the getter's fresh +1 (releasing it on the next `Current` and at its
// Dispose) and hands out the borrow, so the drains' one retain per element is
// the only extra reference and the snapshot's free gives it back.
//
// Rows go through `runAotChecked` (generated-code ASan, which also fails a
// leak); every heap row loops 200 times.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// `Current` bodies that each yield a FRESH string "<prefix><i>".
const char* kExprFresh = "  public property Current: string => _p + _i.ToString();\n";
const char* kBlockFresh =
    "  public property Current: string\n"
    "    get => do return _p + _i.ToString(); end;\n"
    "  end Current;\n";
// A block-bodied getter returning a field is also a fresh +1 (the return mints
// one, spec §28.9): the issue's sibling shape.
const char* kBlockField =
    "  public property Current: string\n"
    "    get => do return _s; end;\n"
    "  end Current;\n";
const char* kMethodFresh =
    "  public method Current(): string\n"
    "    return _p + _i.ToString();\n"
    "  end Current;\n";

std::string source(const std::string& currentDecl) {
    return "module Conf;\n"
           "public class FEn: IEnumerator<string>\n"
           "  private _i: int := 0;\n"
           "  private _p: string;\n"
           "  private _s: string;\n"
           "  public constructor(p: string) _p := p; _s := p + \"z\"; end constructor;\n"
           "  public method MoveNext(): bool\n"
           "    if _i >= 3 then return false; end;\n"
           "    _i := _i + 1;\n"
           "    return true;\n"
           "  end MoveNext;\n" +
           currentDecl +
           "end FEn;\n"
           "public class FGen: IEnumerable<string>\n"
           "  private _p: string;\n"
           "  public constructor(p: string) _p := p; end constructor;\n"
           "  public method GetEnumerator(): owned IEnumerator<string>\n"
           "    return new FEn(_p);\n"
           "  end GetEnumerator;\n"
           "end FGen;\n";
}

std::string loopProg(const std::string& src, const std::string& extra,
                     const std::string& body) {
    return src + "public class Program\n" + extra +
           "  public static method Main(): int\n"
           "    var acc := 0;\n"
           "    for var i in 0..<200 do\n" + body +
           "    end for;\n"
           "    Console.WriteLine(acc);\n"
           "    return 0;\n"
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

// Sum over i in 0..<200 of the length of "f" + i.ToString() (1 + digits;
// 10 one-digit, 90 two-digit, 100 three-digit = 490) plus the one-digit
// element index appended: each element is "f<i><k>", k in 1..3.
//   digits(i) + 2 per element => sum over i of (1 + digits(i) + 1).
constexpr int kElem = 200 * 2 + 490;  // one element per iteration

const char* kEveryTerminal =
    "      var v: IEnumerable<string> := new FGen(\"f\" + i.ToString());\n"
    "      acc := acc + v.Count();\n"
    "      acc := acc + v.First().Length;\n"
    "      acc := acc + v.Last().Length;\n"
    "      acc := acc + v.ElementAt(1).Length;\n"
    "      acc := acc + v.Min().Length;\n"
    "      acc := acc + v.Max().Length;\n"
    "      acc := acc + v.ToArray().Count;\n"
    "      if v.Contains(\"f\" + i.ToString() + \"2\") then acc := acc + 1; end;\n";

}  // namespace

// The issue's repro (r43 review probe c_fresh): `Count()` over a named class
// local with an expression-bodied fresh `Current`.
BEZEL_TEST(user_enumerable_fresh_string_current_drain_9866, class_local_count_expr_body) {
    expectClean(loopProg(source(kExprFresh), "",
                         "      var g := new FGen(\"f\" + i.ToString());\n"
                         "      acc := acc + g.Count();\n"),
                std::to_string(200 * 3) + "\n");
}

// Every terminal over an INTERFACE-typed local, expression-bodied fresh
// `Current`: Count 3, First/Last/ElementAt/Min/Max one element each, ToArray 3,
// Contains 1 per iteration.
BEZEL_TEST(user_enumerable_fresh_string_current_drain_9866, iface_local_every_terminal_expr_body) {
    expectClean(loopProg(source(kExprFresh), "", kEveryTerminal),
                std::to_string(200 * 3 + 5 * kElem + 200 * 3 + 200) + "\n");
}

// The same terminals over a CLASS-typed local.
BEZEL_TEST(user_enumerable_fresh_string_current_drain_9866, class_local_every_terminal_expr_body) {
    expectClean(
        loopProg(source(kExprFresh), "",
                 "      var v: FGen := new FGen(\"f\" + i.ToString());\n"
                 "      acc := acc + v.Count();\n"
                 "      acc := acc + v.First().Length;\n"
                 "      acc := acc + v.Last().Length;\n"
                 "      acc := acc + v.ElementAt(1).Length;\n"
                 "      acc := acc + v.Min().Length;\n"
                 "      acc := acc + v.Max().Length;\n"
                 "      acc := acc + v.ToArray().Count;\n"
                 "      if v.Contains(\"f\" + i.ToString() + \"2\") then acc := acc + 1; end;\n"),
        std::to_string(200 * 3 + 5 * kElem + 200 * 3 + 200) + "\n");
}

// A BLOCK-bodied fresh `Current` (class and interface receivers).
BEZEL_TEST(user_enumerable_fresh_string_current_drain_9866, block_body_class_and_iface) {
    expectClean(
        loopProg(source(kBlockFresh), "",
                 "      var v: FGen := new FGen(\"f\" + i.ToString());\n"
                 "      acc := acc + v.Count() + v.First().Length + v.ToArray().Count;\n"
                 "      var w: IEnumerable<string> := new FGen(\"f\" + i.ToString());\n"
                 "      acc := acc + w.Count() + w.Last().Length + w.ToArray().Count;\n"),
        std::to_string(200 * 3 * 4 + 2 * kElem) + "\n");
}

// A block-bodied getter that returns a FIELD (the return mints a +1).
BEZEL_TEST(user_enumerable_fresh_string_current_drain_9866, block_body_returning_field) {
    expectClean(
        loopProg(source(kBlockField), "",
                 "      var v: FGen := new FGen(\"f\" + i.ToString());\n"
                 "      acc := acc + v.Count() + v.First().Length + v.ToArray().Count;\n"
                 "      var w: IEnumerable<string> := new FGen(\"f\" + i.ToString());\n"
                 "      acc := acc + w.Count() + w.Last().Length + w.ToArray().Count;\n"),
        // "f<i>z": 1 + digits + 1
        std::to_string(200 * 3 * 4 + 2 * (200 * 2 + 490)) + "\n");
}

// The METHOD form of `Current()` — REFUSED (fix #11133, §11.2, v0.377).
//
// §11.2 (v0.377): "The two members are also of the same kind: a method matches
// a method, a property a property, and an indexer an indexer. So `public
// method Val(): int` does not implement `readonly property Val: int;`, and a
// method `Current()` does not implement the `Current` of `IEnumerator<T>`".
// `FEn` lists `IEnumerator<string>` (§29.1 declares `readonly property Current:
// string` there), so the method form does not implement it — the class is
// refused at its declaration.
//
// The row used to be an ACCEPT row (the method form was admitted, and the
// fresh string it produced was the issue's own leak shape). The spelling the
// enumerator protocol names is the PROPERTY one, and the rows above pin the
// fresh-string behaviour on it.
BEZEL_TEST(user_enumerable_fresh_string_current_drain_9866,
           method_form_current_is_refused_spec_11_2) {
    auto r = runAot(loopProg(source(kMethodFresh), "",
                             "      var w: IEnumerable<string> := new FGen(\"f\" + i.ToString());\n"
                             "      acc := acc + w.Count() + w.First().Length + w.ToArray().Count;\n"));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "does not implement interface property `Current`"));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "a method does not implement a property"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// A TEMPORARY receiver, the element read in the same full expression and bound
// to a local.
BEZEL_TEST(user_enumerable_fresh_string_current_drain_9866, temporary_receiver) {
    expectClean(
        loopProg(source(kExprFresh),
                 "  public static method Mk(i: int): owned IEnumerable<string>\n"
                 "    return new FGen(\"f\" + i.ToString());\n"
                 "  end Mk;\n",
                 "      acc := acc + new FGen(\"f\" + i.ToString()).First().Length;\n"
                 "      acc := acc + Mk(i).Last().Length;\n"
                 "      var s := new FGen(\"f\" + i.ToString()).ElementAt(2);\n"
                 "      acc := acc + s.Length;\n"
                 "      acc := acc + Mk(i).ToArray().Count;\n"),
        std::to_string(3 * kElem + 200 * 3) + "\n");
}

// The `ToArray` result outlives the source and is read afterwards.
BEZEL_TEST(user_enumerable_fresh_string_current_drain_9866, toarray_result_outlives_source) {
    expectClean(
        loopProg(source(kExprFresh),
                 "  public static method Snap(i: int): owned Array<string>\n"
                 "    var v: IEnumerable<string> := new FGen(\"f\" + i.ToString());\n"
                 "    return v.ToArray();\n"
                 "  end Snap;\n",
                 "      using var a := Snap(i);\n"
                 "      acc := acc + a[0].Length + a[2].Length;\n"),
        std::to_string(2 * kElem) + "\n");
}
