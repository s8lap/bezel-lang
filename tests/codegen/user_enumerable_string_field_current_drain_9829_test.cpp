// Regression tests for issue #9829 -- the stdlib §5 terminal drain over a user
// `IEnumerable<string>` whose enumerator's `Current` returns a FIELD.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §29.1 (v0.360): `IEnumerator<T>.Current` is a borrow the enumerator
//     owns; §28.9 / §28.11: a runtime-managed reference (a `string`) is
//     released exactly once, and an `Array<string>` slot is a +1 its array
//     gives back when it is freed.
//   * spec §28.3.11 *Unbound owned temporaries*: a temporary is discharged at
//     the end of the full expression, after every use of it.
//   * stdlib §5 (v0.360): the element terminals (`First`, `Last`, `ElementAt`,
//     `Min`, `Max`) return "the element, sourced from the receiver"; `Count`
//     and `Contains` read the sequence once; `ToArray` returns a fresh `owned`
//     array whose slots are the elements.
//
// THE DEFECT (MEASURED on r30-c1, `bezelc --sanitize=address`):
//   (a) over an INTERFACE-typed receiver (`var v: IEnumerable<string> := ...`)
//       `materializeVtableIEnumerableToArray` retained every element and the
//       lazy wrap (`bz_lazy_from_owned_array`) never released one: 7000 B in
//       400 allocations per 200 `Count()` calls;
//   (b) over a CLASS-typed receiver the lazy wrap released the snapshot's +1
//       BEFORE the terminal read the element: heap-use-after-free for
//       `First()` / `ToArray()` / `Min()` / `Contains(...)`.
//
// THE FIX queues the drain's snapshot on the K8 full-expression boundary (the
// array free gives each +1 back there, after every use), the lazy source
// borrowing it; `ToArray`'s result takes its own +1.
//
// Rows go through `runAotChecked` (generated-code ASan, which also fails a
// leak); every heap row loops 200 times.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

// A user `IEnumerable<string>` whose `Current` returns the enumerator's FIELD,
// `_n` times. `Current` is expression-bodied (a +0 borrow of the field; the
// block-bodied and fresh-producing getters are #9866's, a different count).
const std::string kExprField =
    "module Conf;\n"
    "public class SEn: IEnumerator<string>\n"
    "  private _i: int := 0;\n"
    "  private _n: int;\n"
    "  private _v: string;\n"
    "  public constructor(v: string, n: int) _v := v; _n := n; end constructor;\n"
    "  public method MoveNext(): bool\n"
    "    if _i >= _n then return false; end;\n"
    "    _i := _i + 1;\n"
    "    return true;\n"
    "  end MoveNext;\n"
    "  public property Current: string => _v;\n"
    "end SEn;\n"
    "public class SGen: IEnumerable<string>\n"
    "  private _v: string;\n"
    "  private _n: int;\n"
    "  public constructor(v: string, n: int) _v := v; _n := n; end constructor;\n"
    "  public method GetEnumerator(): owned IEnumerator<string>\n"
    "    return new SEn(_v, _n);\n"
    "  end GetEnumerator;\n"
    "end SGen;\n";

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

// Sum over i in 0..<200 of the length of "f" + i.ToString(): 1 + digits
// (10 one-digit, 90 two-digit, 100 three-digit = 10 + 180 + 300 = 490).
constexpr int kTag = 200 + 490;

}  // namespace

// (a) The issue's repro: `Count()` over an INTERFACE-typed named local.
BEZEL_TEST(user_enumerable_string_field_current_drain_9829, iface_local_count) {
    expectClean(loopProg(kExprField, "",
                         "      var v: IEnumerable<string> := new SGen(\"f\" + i.ToString(), 3);\n"
                         "      acc := acc + v.Count();\n"),
                std::to_string(200 * 3) + "\n");
}

// (a) Every §5 terminal over an interface-typed named local, expression-bodied
// `Current`.
BEZEL_TEST(user_enumerable_string_field_current_drain_9829, iface_local_every_terminal_expr_body) {
    expectClean(
        loopProg(kExprField, "",
                 "      var v: IEnumerable<string> := new SGen(\"f\" + i.ToString(), 3);\n"
                 "      acc := acc + v.First().Length;\n"
                 "      acc := acc + v.Last().Length;\n"
                 "      acc := acc + v.ElementAt(1).Length;\n"
                 "      acc := acc + v.Min().Length;\n"
                 "      acc := acc + v.Max().Length;\n"
                 "      acc := acc + v.ToArray().Count;\n"
                 "      if v.Contains(\"f\" + i.ToString()) then acc := acc + 1; end;\n"),
        std::to_string(5 * kTag + 200 * 3 + 200) + "\n");
}

// (b) A CLASS-typed named local whose ENUMERATOR builds its own string: that
// string's only holder besides the snapshot is the enumerator, which the drain
// disposes, so the element terminals read an element the snapshot alone still
// holds (heap-use-after-free on r30-c1: `First` / `ToArray` / `Min` /
// `Contains`, the review probe b_class_first).
BEZEL_TEST(user_enumerable_string_field_current_drain_9829, class_local_enumerator_owned_string) {
    expectClean(
        loopProg(
            "module Conf;\n"
            "public class TEnum: IEnumerator<string>\n"
            "  private _i: int := 0;\n"
            "  private _s: string;\n"
            "  public constructor(k: int)\n"
            "    _s := \"s\" + (k + 3).ToString();\n"
            "  end constructor;\n"
            "  public method MoveNext(): bool\n"
            "    _i := _i + 1;\n"
            "    return _i <= 4;\n"
            "  end MoveNext;\n"
            "  public property Current: string => _s;\n"
            "end TEnum;\n"
            "public class TSource: IEnumerable<string>\n"
            "  private _k: int;\n"
            "  public constructor(k: int) _k := k; end constructor;\n"
            "  public method GetEnumerator(): owned IEnumerator<string>\n"
            "    return new TEnum(_k);\n"
            "  end GetEnumerator;\n"
            "end TSource;\n",
            "",
            "      var v: TSource := new TSource(i);\n"
            "      acc := acc + v.First().Length;\n"
            "      acc := acc + v.Last().Length;\n"
            "      acc := acc + v.ToArray().Count;\n"
            "      acc := acc + v.Min().Length;\n"
            "      if v.Contains(\"s\" + (i + 3).ToString()) then acc := acc + 1; end;\n"),
        // First/Last/Min read "s<i+3>" (length 1 + digits; i+3 in 3..202:
        // 7 one-digit, 90 two-digit, 103 three-digit => 696 over the loop),
        // ToArray().Count is 4, Contains adds 1: 3 * 696 + 200 * 5 = 3088.
        "3088\n");
}

// (b) A CLASS-typed named local over a shared-field `Current`, every terminal
// (a base-green CONTROL: the generator's own field keeps each string alive).
BEZEL_TEST(user_enumerable_string_field_current_drain_9829, control_class_local_every_terminal_shared_field) {
    expectClean(
        loopProg(kExprField, "",
                 "      var v: SGen := new SGen(\"f\" + i.ToString(), 3);\n"
                 "      acc := acc + v.First().Length;\n"
                 "      acc := acc + v.Last().Length;\n"
                 "      acc := acc + v.ElementAt(1).Length;\n"
                 "      acc := acc + v.Min().Length;\n"
                 "      acc := acc + v.Max().Length;\n"
                 "      acc := acc + v.Count();\n"
                 "      acc := acc + v.ToArray().Count;\n"
                 "      if v.Contains(\"f\" + i.ToString()) then acc := acc + 1; end;\n"),
        std::to_string(5 * kTag + 200 * 3 + 200 * 3 + 200) + "\n");
}

// A TEMPORARY receiver (class and interface): the element is read after the
// call, in the same full expression, and bound to a local.
BEZEL_TEST(user_enumerable_string_field_current_drain_9829, temporary_receiver_class_and_iface) {
    expectClean(
        loopProg(kExprField,
                 "  public static method Mk(i: int): owned IEnumerable<string>\n"
                 "    return new SGen(\"f\" + i.ToString(), 3);\n"
                 "  end Mk;\n",
                 "      acc := acc + new SGen(\"f\" + i.ToString(), 3).First().Length;\n"
                 "      acc := acc + Mk(i).Last().Length;\n"
                 "      var s := new SGen(\"f\" + i.ToString(), 3).ElementAt(2);\n"
                 "      acc := acc + s.Length;\n"
                 "      acc := acc + Mk(i).ToArray().Count;\n"),
        std::to_string(3 * kTag + 200 * 3) + "\n");
}

// The result of `ToArray` outlives the receiver: it owns its own reference to
// every element (stdlib §5; spec §28.11), and reading it after the source's
// scope is gone is sound.
// (a CONTROL, base-green: the result owns its references on both sides)
BEZEL_TEST(user_enumerable_string_field_current_drain_9829, control_toarray_result_outlives_source) {
    expectClean(
        loopProg(kExprField,
                 "  public static method Snap(i: int): owned Array<string>\n"
                 "    var v: IEnumerable<string> := new SGen(\"f\" + i.ToString(), 3);\n"
                 "    return v.ToArray();\n"
                 "  end Snap;\n",
                 "      using var a := Snap(i);\n"
                 "      acc := acc + a[0].Length + a[2].Length;\n"),
        std::to_string(2 * kTag) + "\n");
}
