// Regression tests for issue #9851 -- a stdlib §5 ELEMENT terminal over an
// unbound temporary receiver of a user class implementing `IEnumerable<T>`
// (`new SGen(s).First().Length`) read the element after the receiver was
// discharged.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §28.3.11 *Unbound owned temporaries* (v0.360): such a temporary "is
//     disposed at the end of the full expression in which it is produced,
//     after every use of it within that expression has completed".
//   * stdlib §5 (v0.360), the element-result table: `First` / `Last` /
//     `Single` / `ElementAt`, their `*OrNull` and predicate forms, and
//     `Min()` / `Max()` return "the element, sourced from the receiver",
//     usable while the element's backing is live.
//   So in `new SGen(s).First().Length` the `.Length` read is a use of the
//   receiver within its full expression, and the receiver must still be live.
//
// THE DEFECT (MEASURED on r30-c1 under ASan, the issue's repro): a
// heap-use-after-free. `materializeUserEnumerableToArray` drained the user
// source through the §29.11 wrapper and the wrapper, which OWNED the
// temporary, disposed it at the drain's end -- before the terminal's result
// was read. A `string` element's last reference was then the snapshot's,
// which the terminal released; a class element was the source's owned field.
// The disposal order is also observable without a sanitizer: a destructor on
// the source printed BEFORE the expression's own output.
//
// THE FIX moves the temporary's discharge to the K8 full-expression boundary
// (the queue `queueFreshReceiverTempK8` feeds) and builds the wrapper not
// owning it.
//
// Rows go through `runAotChecked` (generated-code ASan); every heap row loops.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

// A user `IEnumerable<string>` yielding its `_v` `_n` times.
const std::string kStrSource =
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

// sum over i in 0..<200 of the length of "<c>" + i.ToString(): 1 + digits.
// digits: 10 one-digit, 90 two-digit, 100 three-digit = 10+180+300 = 490.
constexpr int kOneTag = 200 + 490;

}  // namespace

// The issue's own repro (r1_nongeneric_temp.bzl), 200 iterations.
BEZEL_TEST(temp_receiver_element_terminal_9851, issue_repro_first_length) {
    expectClean(loopProg(kStrSource, "",
                         "      acc := acc + new SGen(\"tmp\" + i.ToString(), 3)"
                         ".First().Length;\n"),
                std::to_string(200 * 3 + 490) + "\n");
}

// Every element terminal of the stdlib §5 table over the temporary.
BEZEL_TEST(temp_receiver_element_terminal_9851, every_element_terminal) {
    expectClean(
        loopProg(kStrSource, "",
                 "      acc := acc + new SGen(\"a\" + i.ToString(), 3).Last().Length;\n"
                 "      acc := acc + new SGen(\"a\" + i.ToString(), 3).ElementAt(1).Length;\n"
                 "      acc := acc + new SGen(\"a\" + i.ToString(), 1).Single().Length;\n"
                 "      acc := acc + new SGen(\"a\" + i.ToString(), 3).FirstOrNull()!.Length;\n"
                 "      acc := acc + new SGen(\"a\" + i.ToString(), 3).Min().Length;\n"
                 "      acc := acc + new SGen(\"a\" + i.ToString(), 3).Max().Length;\n"
                 "      acc := acc + new SGen(\"a\" + i.ToString(), 3)"
                 ".First(lambda(x) => x.Length > 0).Length;\n"),
        std::to_string(7 * kOneTag) + "\n");
}

// The receiver is a call declared to return `owned SGen`; the element is
// passed as an argument, and bound to a local.
BEZEL_TEST(temp_receiver_element_terminal_9851, owned_call_receiver_argument_and_local) {
    expectClean(
        loopProg(kStrSource,
                 "  public static method Mk(i: int): owned SGen\n"
                 "    return new SGen(\"m\" + i.ToString(), 3);\n"
                 "  end Mk;\n"
                 "  public static method Len(s: string): int\n"
                 "    return s.Length;\n"
                 "  end Len;\n",
                 "      acc := acc + Mk(i).First().Length;\n"
                 "      acc := acc + Len(new SGen(\"p\" + i.ToString(), 3).First());\n"
                 "      var s := new SGen(\"q\" + i.ToString(), 3).Last();\n"
                 "      acc := acc + s.Length;\n"),
        std::to_string(3 * kOneTag) + "\n");
}

// The element stored by an assignment, to a local and to a field: the store
// is inside the assignment's full expression (§28.3.11), so the source is
// still live when the store takes its reference.
BEZEL_TEST(temp_receiver_element_terminal_9851, assignment_to_local_and_field) {
    expectClean(
        loopProg(kStrSource + "public class H\n"
                              "  public S: string := \"\";\n"
                              "  public constructor() end constructor;\n"
                              "end H;\n",
                 "",
                 "      var s := \"\";\n"
                 "      s := new SGen(\"q\" + i.ToString(), 3).Last();\n"
                 "      acc := acc + s.Length;\n"
                 "      var h := new H();\n"
                 "      h.S := new SGen(\"f\" + i.ToString(), 3).First();\n"
                 "      acc := acc + h.S.Length;\n"),
        std::to_string(2 * kOneTag) + "\n");
}

// A generic source `Gen<string>` (the issue's p6i probe).
BEZEL_TEST(temp_receiver_element_terminal_9851, generic_source) {
    const std::string src =
        "module Conf;\n"
        "public class GEn<T>: IEnumerator<T>\n"
        "  private _i: int := 0;\n"
        "  private _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    if _i >= 3 then return false; end;\n"
        "    _i := _i + 1;\n"
        "    return true;\n"
        "  end MoveNext;\n"
        "  public property Current: T => _v;\n"
        "end GEn;\n"
        "public class Gen<T>: IEnumerable<T>\n"
        "  private _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<T>\n"
        "    return new GEn<T>(_v);\n"
        "  end GetEnumerator;\n"
        "end Gen;\n";
    expectClean(loopProg(src, "",
                         "      acc := acc + new Gen<string>(\"t\" + i.ToString())"
                         ".First().Length;\n"
                         "      acc := acc + new Gen<string>(\"t\" + i.ToString())"
                         ".ElementAt(2).Length;\n"),
                std::to_string(2 * kOneTag) + "\n");
}

// A CLASS element held by the source's owned field.
BEZEL_TEST(temp_receiver_element_terminal_9851, class_element) {
    const std::string src =
        "module Conf;\n"
        "public class Box\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "end Box;\n"
        "public class BEn: IEnumerator<Box>\n"
        "  private _i: int := 0;\n"
        "  private _b: Box;\n"
        "  public constructor(b: Box) _b := b; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    if _i >= 3 then return false; end;\n"
        "    _i := _i + 1;\n"
        "    return true;\n"
        "  end MoveNext;\n"
        "  public property Current: Box => _b;\n"
        "end BEn;\n"
        "public class BGen: IEnumerable<Box>\n"
        "  private owned _b: Box;\n"
        "  public constructor(v: int) _b := new Box(v); end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<Box>\n"
        "    return new BEn(_b);\n"
        "  end GetEnumerator;\n"
        "end BGen;\n";
    // 3 * sum(0..199) = 3 * 19900
    expectClean(loopProg(src, "",
                         "      acc := acc + new BGen(i).First().V;\n"
                         "      acc := acc + new BGen(i).Last().V;\n"
                         "      acc := acc + new BGen(i).ElementAt(2).V;\n"),
                "59700\n");
}

// §28.3.11's order: the temporary's destructor runs AFTER the expression's
// own use (`Console.WriteLine(...)`), the §28.3 `widget temp` / `dispose temp`
// shape. Observable without a sanitizer. The named local `g` is disposed at
// its scope end, after "end".
BEZEL_TEST(temp_receiver_element_terminal_9851, dispose_runs_after_the_use) {
    const std::string src =
        "module Conf;\n"
        "public class SEn: IEnumerator<string>\n"
        "  private _i: int := 0;\n"
        "  private _v: string;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    if _i >= 2 then return false; end;\n"
        "    _i := _i + 1;\n"
        "    return true;\n"
        "  end MoveNext;\n"
        "  public property Current: string => _v;\n"
        "end SEn;\n"
        "public class DGen: IEnumerable<string>\n"
        "  private _v: string;\n"
        "  public constructor(v: string) _v := v; end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<string>\n"
        "    return new SEn(_v);\n"
        "  end GetEnumerator;\n"
        "  destructor\n"
        "    Console.WriteLine(\"dispose \" + _v);\n"
        "  end destructor;\n"
        "end DGen;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(new DGen(\"a\").First() + \"!\");\n"
        "    var g := new DGen(\"b\");\n"
        "    Console.WriteLine(g.First() + \"!\");\n"
        "    Console.WriteLine(\"end\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(src, "a!\ndispose a\nb!\nend\ndispose b\n");
}

// CONTROL (never-worse): a NAMED local source keeps its own scope-end
// disposal; its element terminals are unchanged.
BEZEL_TEST(temp_receiver_element_terminal_9851, control_named_local_source) {
    expectClean(loopProg(kStrSource, "",
                         "      var g := new SGen(\"n\" + i.ToString(), 3);\n"
                         "      acc := acc + g.First().Length + g.Last().Length;\n"),
                std::to_string(2 * kOneTag) + "\n");
}
