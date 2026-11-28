// Regression tests for issue #9563 -- a stdlib §5 terminal over a USER
// enumerator that THROWS MID-DRAIN leaks the snapshot the operator took.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §28.3 *Exception-path discharge* (v0.360): "Owned locals and owned
//     parameters that are live when an exception propagates out of their
//     enclosing block are disposed ... Exceptions therefore do not produce
//     leaks"; §28.3.11 gives an unbound temporary the same discharge.
//   * spec §28.9 (v0.360): a runtime-managed reference (a `string`) is
//     released exactly once, on the exception edge as on the normal one.
//   * stdlib §5 (v0.360): the §5 terminals (`Count`, `Sum`, `Min`, `Max`,
//     `Any`, `All`, `First`, `ToArray`, `Contains`, `Aggregate`) are defined
//     over any `IEnumerable<T>`, including a user class implementing it.
//
// THE DEFECT (MEASURED on the base, r30-c1 @ 45b972eef, the issue's repro):
// `v.Count()` over an `IEnumerable<int>`-typed user source whose enumerator
// throws on its third `MoveNext` printed the right result and leaked 35200 B
// in 800 allocations over 200 iterations -- the snapshot buffer the terminal
// materialises (`bz_array_alloc`), the per-consumption enumerator and the
// wrapper that owns it. The drain's `MoveNext` gate unwound only the ENCLOSING
// scopes; the three values the drain itself holds were on no scope's list.
// The concrete-class receiver (`var v := new TSource()`) takes the sibling
// materializer and leaked the same way; a throw from `Current` was not even
// gated in the interface-typed drain.
//
// THE FIX gives the drain's own exception edge the cleanup the normal edge
// performs: it frees the half-built snapshot (releasing the `string` elements
// it had retained) and disposes the enumerator / wrapper (and a temporary
// source) before routing the fault outward.
//
// ⇒ EVERY ROW BELOW IS RED ON THE BASE (the sanitizer fires and the program
// exits non-zero) and GREEN after the fix. The rows go through
// `runAotChecked`, which arms LeakSanitizer by construction, and every program
// loops 200 times so a one-shot residue cannot hide.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::runAotChecked;

namespace {

// A user enumerator over `elem` and the user source that hands it out. The
// enumerator throws from `MoveNext` when `_i = throwAt`, or from `Current`
// when `_i = curThrowAt`; -1 disables a throw point. `Current` is
// `curExpr` (for a string element: a field minted in the constructor, so the
// string is a real heap reference rather than an immortal literal).
std::string source(const std::string& elem, int throwAt, int curThrowAt,
                   const std::string& extraFields = "",
                   const std::string& ctorBody = "",
                   const std::string& curExpr = "_i") {
    std::string s = "module Conf;\n"
                    "public class TEnum: IEnumerator<" + elem + ">\n"
                    "  private _i: int := 0;\n" + extraFields +
                    "  public constructor()\n" + ctorBody + "  end constructor;\n"
                    "  public method MoveNext(): bool\n";
    if (throwAt >= 0)
        s += "    if _i = " + std::to_string(throwAt) +
             " then throw new InvalidOperationException(\"boom\"); end;\n";
    s += "    _i := _i + 1;\n"
         "    return _i <= 4;\n"
         "  end MoveNext;\n";
    if (curThrowAt >= 0)
        s += "  public property Current: " + elem + "\n"
             "    get => do\n"
             "      if _i = " + std::to_string(curThrowAt) +
             " then throw new InvalidOperationException(\"boom\"); end;\n"
             "      return " + curExpr + ";\n"
             "    end;\n"
             "  end Current;\n";
    else
        s += "  public property Current: " + elem + " => " + curExpr + ";\n";
    s += "end TEnum;\n"
         "public class TSource: IEnumerable<" + elem + ">\n"
         "  public constructor() end constructor;\n"
         "  public method GetEnumerator(): owned IEnumerator<" + elem + ">\n"
         "    return new TEnum();\n"
         "  end GetEnumerator;\n"
         "end TSource;\n";
    return s;
}

// One program: `decl` is the receiver type of `v` (`IEnumerable<int>` for the
// vtable-backed drain, `TSource` for the user-class drain), `uses` is a list of
// statements each run in its OWN try over the same `v`, `extra` is any helper
// member of `Program`. `caught` counts the exceptions the handlers took.
std::string prog(const std::string& src, const std::string& decl,
                 const std::vector<std::string>& uses,
                 const std::string& extra = "") {
    std::string body;
    for (const auto& u : uses)
        body += "      try\n        " + u + "\n      catch\n"
                "        var e: InvalidOperationException => caught := caught + 1;\n"
                "      end;\n";
    return src +
           "public class Program\n" + extra +
           "  public static method Main()\n"
           "    var caught := 0;\n"
           "    var total := 0;\n"
           "    for var i in 0..<200 do\n"
           "      var v: " + decl + " := new TSource();\n" + body +
           "    end for;\n"
           "    Console.WriteLine(caught);\n"
           "    Console.WriteLine(total);\n"
           "  end Main;\n"
           "end Program;\n";
}

const char* kIface = "IEnumerable<int>";

void expectClean(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

const std::vector<std::string> kAllTerminals = {
    "total := total + v.Count();",
    "total := total + v.Sum();",
    "total := total + v.Min();",
    "total := total + v.Max();",
    "if v.Any() then total := total + 1; end;",
    "if v.All(lambda(x) => x > 0) then total := total + 1; end;",
    "total := total + v.First();",
    "total := total + v.ToArray().Count;",
    "if v.Contains(3) then total := total + 1; end;",
    "total := total + v.Aggregate(0, lambda(a, x) => a + x);",
};

}  // namespace

// The issue's own program: `Count()` over an `IEnumerable<int>`-typed local
// whose enumerator throws on the third `MoveNext`. 200 throws caught.
// MEASURED on the base: 35200 B leaked in 800 allocations.
BEZEL_TEST(materialize_drain_throw_leak_9563,
           count_over_interface_source_throwing_mid_drain_leaks_nothing) {
    expectClean(prog(source("int", 2, -1), kIface,
                     {"total := total + v.Count();"}),
                "200\n0\n");
}

// The sibling materializer: the receiver is the concrete user class, so the
// §29.11 wrapper is built at the call (`materializeUserEnumerableToArray`).
BEZEL_TEST(materialize_drain_throw_leak_9563,
           count_over_user_class_source_throwing_mid_drain_leaks_nothing) {
    expectClean(prog(source("int", 2, -1), "TSource",
                     {"total := total + v.Count();"}),
                "200\n0\n");
}

// A throw on the FIRST `MoveNext`: the snapshot is empty, the enumerator and
// the buffer still have to be given back. `First()` is the early-exit
// terminal.
BEZEL_TEST(materialize_drain_throw_leak_9563,
           first_movenext_throwing_leaks_nothing_interface_receiver) {
    expectClean(prog(source("int", 0, -1), kIface,
                     {"total := total + v.First();"}),
                "200\n0\n");
}

BEZEL_TEST(materialize_drain_throw_leak_9563,
           first_movenext_throwing_leaks_nothing_user_class_receiver) {
    expectClean(prog(source("int", 0, -1), "TSource",
                     {"total := total + v.First();"}),
                "200\n0\n");
}

// A throw from `Current` (a getter that raises on the third read) -- the
// interface-typed drain did not gate `Current` at all on the base.
BEZEL_TEST(materialize_drain_throw_leak_9563,
           current_throwing_leaks_nothing_interface_receiver) {
    expectClean(prog(source("int", -1, 2), kIface,
                     {"total := total + v.ToArray().Count;"}),
                "200\n0\n");
}

BEZEL_TEST(materialize_drain_throw_leak_9563,
           current_throwing_leaks_nothing_user_class_receiver) {
    expectClean(prog(source("int", -1, 2), "TSource",
                     {"total := total + v.ToArray().Count;"}),
                "200\n0\n");
}

// Every §5 terminal the brief names, each over a throwing enumerator, each in
// its own `try`: 10 throws x 200 iterations.
BEZEL_TEST(materialize_drain_throw_leak_9563,
           every_terminal_over_a_throwing_interface_source_leaks_nothing) {
    expectClean(prog(source("int", 2, -1), kIface, kAllTerminals), "2000\n0\n");
}

BEZEL_TEST(materialize_drain_throw_leak_9563,
           every_terminal_over_a_throwing_user_class_source_leaks_nothing) {
    expectClean(prog(source("int", 2, -1), "TSource", kAllTerminals),
                "2000\n0\n");
}

// A `string` element: the drain retains each string it snapshots (§28.9), so
// the half-built snapshot must RELEASE them. The string is minted in the
// enumerator's constructor so it is a heap reference, not an immortal literal.
BEZEL_TEST(materialize_drain_throw_leak_9563,
           string_elements_released_on_the_exception_edge_user_class_receiver) {
    expectClean(prog(source("string", 2, -1, "  private _s: string;\n",
                            "    _s := \"s\" + (1 + 2).ToString();\n", "_s"),
                     "TSource", {"total := total + v.Count();"}),
                "200\n0\n");
}

BEZEL_TEST(materialize_drain_throw_leak_9563,
           string_elements_released_on_the_exception_edge_interface_receiver) {
    expectClean(prog(source("string", 2, -1, "  private _s: string;\n",
                            "    _s := \"s\" + (1 + 2).ToString();\n", "_s"),
                     "IEnumerable<string>", {"total := total + v.Count();"}),
                "200\n0\n");
}

// A lazy operator ahead of the terminal: the receiver of `Where` is the
// throwing source.
BEZEL_TEST(materialize_drain_throw_leak_9563,
           lazy_operator_ahead_of_the_terminal_leaks_nothing) {
    expectClean(prog(source("int", 2, -1), kIface,
                     {"total := total + v.Where(lambda(x) => x > 0).Count();"}),
                "200\n0\n");
}

// The exception is caught at an OUTER frame: the helper returns through no
// handler of its own.
BEZEL_TEST(materialize_drain_throw_leak_9563,
           exception_caught_two_frames_up_leaks_nothing) {
    expectClean(prog(source("int", 2, -1), kIface,
                     {"total := total + Run(v);"},
                     "  public static method Run(s: IEnumerable<int>): int\n"
                     "    return s.Count();\n"
                     "  end Run;\n"),
                "200\n0\n");
}

// A TEMPORARY source (no owning binding): the drain owns the source too, so
// the exception edge disposes it (both a `new` and an `owned`-returning call).
BEZEL_TEST(materialize_drain_throw_leak_9563,
           temporary_source_throwing_mid_drain_leaks_nothing) {
    expectClean(
        source("int", 2, -1) +
        "public class Program\n"
        "  public static method Make(): owned IEnumerable<int>\n"
        "    return new TSource();\n"
        "  end Make;\n"
        "  public static method Main()\n"
        "    var caught := 0;\n"
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      try total := total + new TSource().Count();\n"
        "      catch var e: InvalidOperationException => caught := caught + 1; end;\n"
        "      try total := total + Make().Count();\n"
        "      catch var e2: InvalidOperationException => caught := caught + 1; end;\n"
        "    end for;\n"
        "    Console.WriteLine(caught);\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "400\n0\n");
}

// A compiler-generated `yield` iterator that throws mid-drain (the state
// machine's enumerator, not a user class).
BEZEL_TEST(materialize_drain_throw_leak_9563,
           yield_iterator_throwing_mid_drain_leaks_nothing) {
    expectClean(
        std::string("module Conf;\n"
        "public class Program\n"
        "  public static method Gen(): IEnumerable<int>\n"
        "    yield return 1;\n"
        "    yield return 2;\n"
        "    throw new InvalidOperationException(\"boom\");\n"
        "  end Gen;\n"
        "  public static method Main()\n"
        "    var caught := 0;\n"
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      try total := total + Gen().Count();\n"
        "      catch var e: InvalidOperationException => caught := caught + 1; end;\n"
        "      var g := Gen();\n"
        "      try total := total + g.Sum();\n"
        "      catch var e2: InvalidOperationException => caught := caught + 1; end;\n"
        "    end for;\n"
        "    Console.WriteLine(caught);\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n"),
        "400\n0\n");
}

// The terminal runs inside an `async` method (the exception surfaces in the
// async body's own frame).
BEZEL_TEST(materialize_drain_throw_leak_9563,
           terminal_inside_an_async_method_leaks_nothing) {
    std::string p = source("int", 2, -1);
    p += "public class Program\n"
         "  public static async method Main(): Task<int>\n"
         "    var caught := 0;\n"
         "    var total := 0;\n"
         "    for var i in 0..<200 do\n"
         "      try\n"
         "        var v: IEnumerable<int> := new TSource();\n"
         "        total := total + v.Count();\n"
         "      catch\n"
         "        var e: InvalidOperationException => caught := caught + 1;\n"
         "      end;\n"
         "    end for;\n"
         "    Console.WriteLine(caught);\n"
         "    Console.WriteLine(total);\n"
         "    return 0;\n"
         "  end Main;\n"
         "end Program;\n";
    expectClean(p, "200\n0\n");
}

// CONTROL (never-worse): a drain that does NOT throw is unchanged -- same
// result, clean under the sanitizer, on both receivers.
BEZEL_TEST(materialize_drain_throw_leak_9563,
           control_non_throwing_drain_is_unchanged) {
    expectClean(prog(source("int", -1, -1), kIface,
                     {"total := total + v.Count() + v.Sum();"}),
                "0\n2800\n");
    expectClean(prog(source("int", -1, -1), "TSource",
                     {"total := total + v.Count() + v.Sum();"}),
                "0\n2800\n");
}
